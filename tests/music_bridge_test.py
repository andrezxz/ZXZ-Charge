from pathlib import Path
import http.client, re, subprocess, time, sys
token=re.search(r'"([0-9a-f]+)"',Path('src/music_token.h').read_text())[1]
p=subprocess.Popen([sys.argv[1] if len(sys.argv) > 1 else 'build/music_bridge_test.exe'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,
                   text=True,creationflags=subprocess.CREATE_NO_WINDOW)
try:
    assert p.stdout.readline().strip()=='ready'
    def sync(body, path=None, origin='chrome-extension://'+'a'*32):
        conn=http.client.HTTPConnection('127.0.0.1',47864,timeout=3)
        conn.request('POST', path or '/'+token+'/sync', body=body,
                     headers={'Origin':origin,'Content-Type':'text/plain'})
        try:
            response=conn.getresponse()
            return response.status,response.read()
        finally: conn.close()
    try: sync('test',origin='https://example.org')
    except (http.client.RemoteDisconnected,ConnectionAbortedError,ConnectionResetError): pass
    else: raise AssertionError('Non-extension origin accepted')
    assert sync('webtab\n1\nTitle\nArtist\n0\n1')==(200,b'')
    p.stdin.write('snapshot\n');p.stdin.flush()
    assert p.stdout.readline().strip()=='1 1'
    try: sync('webtab\n0\nForged\nArtist\n0\n1','/wrong/sync')
    except (http.client.RemoteDisconnected,ConnectionAbortedError,ConnectionResetError): pass
    else: raise AssertionError('Invalid authentication accepted')
    assert sync('webtab\n0\nTitle\nArtist\n0\n1')==(200,b'')
    p.stdin.write('snapshot\n');p.stdin.flush()
    assert p.stdout.readline().strip()=='1 0'
    time.sleep(12.3)
    p.stdin.write('snapshot\n');p.stdin.flush()
    assert p.stdout.readline().strip()=='0 0'
    p.stdin.write('stop\n');p.stdin.flush()
    assert p.stdout.readline().strip()=='passed'
    assert p.wait(timeout=5)==0
    print('PASS native state, command acknowledgement, tab selection, HTTP authentication, expiry and restart')
finally:
    if p.poll() is None: p.kill()
