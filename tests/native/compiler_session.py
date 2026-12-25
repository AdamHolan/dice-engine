"""Transport for the C runner. Each request runs the ordinary compiler CLI."""
import contextlib
import io
import os
import signal
import sys

sys.path[0] = os.path.dirname(sys.argv[1])
from compile_rules import main

script = sys.argv[1]
signal.alarm(0)
while request := os.read(0, 65536):
    signal.alarm(30)
    mode, *paths = map(os.fsdecode, request[:-1].split(b"\0"))
    if mode:
        os.environ["TREEDALE_TURN_MODE"] = mode
    else:
        os.environ.pop("TREEDALE_TURN_MODE", None)
    sys.argv = [script, *paths]
    out, err = io.StringIO(), io.StringIO()
    status = 0
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        try:
            main()
        except SystemExit as exc:
            status = exc.code
    # One packet per call. Unexpected exceptions terminate the session.
    reply = bytes([status]) + out.getvalue().encode() + b"\0" + err.getvalue().encode()
    if os.write(1, reply) != len(reply):
        raise RuntimeError("incomplete compiler response")
    signal.alarm(0)
