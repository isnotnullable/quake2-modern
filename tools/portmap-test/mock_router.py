#!/usr/bin/env python3
"""A pretend home router for testing qcommon/net_portmap.c without one.

Answers SSDP discovery (UDP), serves a UPnP IGD device description and the
WANIPConnection SOAP actions (HTTP), and speaks NAT-PMP (UDP), all on
127.0.0.1.  Each request is logged as one line to the log file so run.sh
can check what the game asked for.

mock_router.py <scenario> <ssdp-port> <http-port> <natpmp-port> <log>

Scenarios:
  ok          UPnP maps the port, public address 203.0.113.7
  cgnat       UPnP maps it, but the router's own address is 100.64.1.2
  refuse      UPnP answers AddPortMapping with error 606 (action not authorized)
  conflict    UPnP answers with 718 (the port belongs to another computer)
  permanent   UPnP only accepts lease 0 (error 725 for anything else)
  chunked     like ok, with chunked HTTP replies and a WANPPPConnection device
  natpmp      no UPnP; NAT-PMP maps the port, public address 198.51.100.9
  none        nothing answers
"""
import socket, sys, threading, re, struct
from http.server import BaseHTTPRequestHandler, HTTPServer

scenario, ssdp_port, http_port, pmp_port, logpath = sys.argv[1], *map(int, sys.argv[2:5]), sys.argv[5]
log = open(logpath, "a", buffering=1)
upnp = scenario not in ("natpmp", "none")
service = "WANPPPConnection" if scenario == "chunked" else "WANIPConnection"
SVC = f"urn:schemas-upnp-org:service:{service}:1"

DESC = f"""<?xml version="1.0"?>
<root xmlns="urn:schemas-upnp-org:device-1-0">
<specVersion><major>1</major><minor>0</minor></specVersion>
<device><deviceType>urn:schemas-upnp-org:device:InternetGatewayDevice:1</deviceType>
<serviceList><service><serviceType>urn:schemas-upnp-org:service:Layer3Forwarding:1</serviceType>
<controlURL>/ctl/L3F</controlURL></service></serviceList>
<deviceList><device><deviceType>urn:schemas-upnp-org:device:WANDevice:1</deviceType>
<deviceList><device><deviceType>urn:schemas-upnp-org:device:WANConnectionDevice:1</deviceType>
<serviceList><service>
  <serviceType>{SVC}</serviceType>
  <serviceId>urn:upnp-org:serviceId:WANIPConn1</serviceId>
  <controlURL>ctl/IPConn</controlURL>
  <eventSubURL>/evt/IPConn</eventSubURL><SCPDURL>/WANIPCn.xml</SCPDURL>
</service></serviceList></device></deviceList></device></deviceList></device></root>"""

def soap_ok(action, inner=""):
    return (f'<?xml version="1.0"?><s:Envelope xmlns:s="http://schemas.xmlsoap.org/soap/envelope/" '
            f's:encodingStyle="http://schemas.xmlsoap.org/soap/encoding/"><s:Body>'
            f'<u:{action}Response xmlns:u="{SVC}">{inner}</u:{action}Response></s:Body></s:Envelope>')

def soap_err(code, desc):
    return ('<?xml version="1.0"?><s:Envelope xmlns:s="http://schemas.xmlsoap.org/soap/envelope/"><s:Body>'
            '<s:Fault><faultcode>s:Client</faultcode><faultstring>UPnPError</faultstring><detail>'
            f'<UPnPError xmlns="urn:schemas-upnp-org:control-1-0"><errorCode>{code}</errorCode>'
            f'<errorDescription>{desc}</errorDescription></UPnPError></detail></s:Fault></s:Body></s:Envelope>')

def arg(body, name):
    m = re.search(rf"<{name}>(.*?)</{name}>", body)
    return m.group(1) if m else ""

class H(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    def log_message(self, *a): pass
    def reply(self, code, body):
        data = body.encode()
        self.send_response(code)
        self.send_header("Content-Type", "text/xml")
        self.send_header("Connection", "close")
        if scenario == "chunked":
            self.send_header("Transfer-Encoding", "chunked")
            self.end_headers()
            for i in range(0, len(data), 100):
                part = data[i:i+100]
                self.wfile.write(b"%x\r\n%s\r\n" % (len(part), part))
            self.wfile.write(b"0\r\n\r\n")
        else:
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)
    def do_GET(self):
        log.write(f"GET {self.path}\n")
        self.reply(200, DESC) if self.path == "/rootDesc.xml" else self.reply(404, "")
    def do_POST(self):
        body = self.rfile.read(int(self.headers.get("Content-Length", 0))).decode()
        action = self.headers.get("SOAPAction", "").strip('"').split("#")[-1]
        if self.path != "/ctl/IPConn" or SVC not in self.headers.get("SOAPAction", ""):
            log.write(f"BADPOST {self.path} {self.headers.get('SOAPAction')}\n")
            return self.reply(500, soap_err(401, "Invalid Action"))
        if action == "AddPortMapping":
            lease = int(arg(body, "NewLeaseDuration") or -1)
            log.write(f"ADD ext={arg(body,'NewExternalPort')} int={arg(body,'NewInternalPort')} "
                      f"client={arg(body,'NewInternalClient')} proto={arg(body,'NewProtocol')} lease={lease}\n")
            if scenario == "refuse":   return self.reply(500, soap_err(606, "Action not authorized"))
            if scenario == "conflict": return self.reply(500, soap_err(718, "ConflictInMappingEntry"))
            if scenario == "permanent" and lease != 0:
                return self.reply(500, soap_err(725, "OnlyPermanentLeasesSupported"))
            return self.reply(200, soap_ok(action))
        if action == "GetExternalIPAddress":
            log.write("GETIP\n")
            ip = "100.64.1.2" if scenario == "cgnat" else "203.0.113.7"
            return self.reply(200, soap_ok(action, f"<NewExternalIPAddress>{ip}</NewExternalIPAddress>"))
        if action == "DeletePortMapping":
            log.write(f"DELETE ext={arg(body,'NewExternalPort')} proto={arg(body,'NewProtocol')}\n")
            return self.reply(200, soap_ok(action))
        self.reply(500, soap_err(401, "Invalid Action"))

def ssdp():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind(("127.0.0.1", ssdp_port))
    while True:
        data, addr = s.recvfrom(2048)
        st = re.search(rb"\nST: (\S+)", data).group(1).decode()
        log.write(f"SSDP {st}\n")
        if upnp and "InternetGatewayDevice:1" in st:
            s.sendto((f"HTTP/1.1 200 OK\r\nCACHE-CONTROL: max-age=120\r\nST: {st}\r\n"
                      f"USN: uuid:mock::{st}\r\nEXT:\r\nSERVER: mock UPnP/1.1\r\n"
                      f"Location: http://127.0.0.1:{http_port}/rootDesc.xml\r\n\r\n").encode(), addr)

def natpmp():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind(("127.0.0.1", pmp_port))
    while True:
        data, addr = s.recvfrom(64)
        if scenario != "natpmp":
            continue
        if data[:2] == b"\0\0":
            log.write("PMP GETIP\n")
            s.sendto(struct.pack(">BBHI4B", 0, 128, 0, 1, 198, 51, 100, 9), addr)
        elif data[:2] == b"\0\1":
            _, _, _, iport, eport, lease = struct.unpack(">BBHHHI", data[:12])
            log.write(f"PMP MAP int={iport} ext={eport} lease={lease}\n")
            s.sendto(struct.pack(">BBHIHHI", 0, 129, 0, 1, iport, eport if lease else 0, lease), addr)

threading.Thread(target=ssdp, daemon=True).start()
threading.Thread(target=natpmp, daemon=True).start()
HTTPServer(("127.0.0.1", http_port), H).serve_forever()
