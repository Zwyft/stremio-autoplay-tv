import sys, pathlib
for p in sys.argv[1:]:
    f = pathlib.Path(p)
    b = f.read_bytes()
    if b"\r\n" in b:
        f.write_bytes(b.replace(b"\r\n", b"\n"))
        print("LF", p)
