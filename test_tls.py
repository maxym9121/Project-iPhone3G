import datetime as dt
import http.server, ssl, threading, tempfile, subprocess, unittest
from pathlib import Path
from cryptography import x509
from cryptography.hazmat.primitives import hashes,serialization as ser
from cryptography.hazmat.primitives.asymmetric import ec

def cert(folder,label):
    key=ec.generate_private_key(ec.SECP256R1())
    name=x509.Name([x509.NameAttribute(x509.NameOID.COMMON_NAME,"localhost")])
    now=dt.datetime.now(dt.timezone.utc)
    crt=(x509.CertificateBuilder().subject_name(name).issuer_name(name)
        .public_key(key.public_key()).serial_number(x509.random_serial_number())
        .not_valid_before(now-dt.timedelta(minutes=1)).not_valid_after(now+dt.timedelta(hours=1))
        .add_extension(x509.SubjectAlternativeName([x509.DNSName("localhost")]),False)
        .sign(key,hashes.SHA256()))
    base=Path(folder)/label
    base.write_bytes(crt.public_bytes(ser.Encoding.PEM))
    base.with_suffix(".key").write_bytes(key.private_bytes(ser.Encoding.PEM,ser.PrivateFormat.PKCS8,ser.NoEncryption()))
    return base

class Page(http.server.BaseHTTPRequestHandler):
    def handle(self):
        try: super().handle()
        except ConnectionResetError: pass
    def log_message(self,*args): pass
    def do_GET(self):
        self.send_response(200)
        self.send_header("Content-Length","524289" if self.path=="/big" else "17")
        self.end_headers()
        try:self.wfile.write(b"x"*524289 if self.path=="/big" else b"<p>Local test</p>")
        except OSError:pass

class TLS(unittest.TestCase):
    def test_https(self):
        with tempfile.TemporaryDirectory(dir="out") as d:
            ca=cert(d,"ca")
            other=cert(d,"other")
            for version in [ssl.TLSVersion.TLSv1_2,ssl.TLSVersion.TLSv1_3]:
                ctx=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
                ctx.minimum_version=ctx.maximum_version=version
                ctx.load_cert_chain(ca,ca.with_suffix(".key"))
                with http.server.HTTPServer(("127.0.0.1",0),Page) as server:
                    server.socket=ctx.wrap_socket(server.socket,server_side=True)
                    threading.Thread(target=server.serve_forever,daemon=True).start()
                    url=f"https://localhost:{server.server_port}"
                    try:
                        reader=Path("out/reader.exe").resolve()
                        read=subprocess.run([reader,url,ca.resolve(),"--bookmark"],cwd=d,capture_output=True,timeout=10)
                        self.assertEqual(read.returncode,0,read.stderr)
                        self.assertEqual(read.stdout.strip(),b"Local test")
                        self.assertEqual((Path(d)/"last.txt").read_text().strip(),"Local test")
                        for filename in ["bookmarks.txt","history.txt"]:
                            self.assertEqual((Path(d)/filename).read_text().splitlines()[-1],url)
                        for endpoint,trust,error in [(url,ca,None),(url,other,60),(url.replace("localhost","127.0.0.1"),ca,60),(url+"/big",ca,23),("http://localhost",ca,1)]:
                            r=subprocess.run([Path("out/net.exe").resolve(),endpoint,trust],capture_output=True,timeout=10)
                            if error:
                                self.assertNotEqual(r.returncode,0)
                                self.assertIn(f"curl={error} ".encode(),r.stderr)
                            else:
                                self.assertEqual(r.returncode,0,r.stderr)
                                print(version.name,r.stderr.decode().strip())
                    finally:server.shutdown()



