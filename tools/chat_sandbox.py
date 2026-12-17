"""Run independent desktop clients against a loopback-only test host."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time


ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, default=ROOT / "build/debug")
    parser.add_argument("--clients", type=int, choices=range(1, 6), default=3)
    args = parser.parse_args()
    build = args.build.resolve()
    suffix = ".exe" if os.name == "nt" else ""
    client = build / "Client" / ("ChatClient" + suffix)
    host = build / "Server" / ("ChatScenarioHost" + suffix)
    if not client.exists() or not host.exists():
        parser.error("Build ChatClient and ChatScenarioHost with BUILD_TESTING=ON first")

    # Keep the databases for inspection after all windows close. Never reuse a live session.
    root = Path(tempfile.mkdtemp(prefix="sandbox-", dir=build))
    print("Test data:", root, flush=True)
    certs = root / "certs"
    subprocess.run([sys.executable, str(ROOT / "tools/gen_dev_cert.py"),
                    "--out", str(certs)], check=True)
    env = {k: v for k, v in os.environ.items() if not k.startswith("MYCHAT_")}
    env.update(MYCHAT_DATA_DIR=str(root), MYCHAT_TLS_CA=str(certs / "server.crt"))
    marker = root / "scenario.running"
    marker.touch()
    processes = []
    server = None
    try:
        with (root / "port.txt").open("w") as output:
            server = subprocess.Popen([str(host)], cwd=root, env=env, stdout=output)
        deadline = time.monotonic() + 10
        while True:
            port = (root / "port.txt").read_text().strip()
            if port.isdecimal() and 0 < int(port) <= 65535:
                break
            if server.poll() is not None or time.monotonic() > deadline:
                raise RuntimeError("Test host did not start")
            time.sleep(0.1)
        print("Loopback port:", port, flush=True)
        # Use a private config.ini without changing the developer's normal endpoint.
        binary = root / client.name
        shutil.copy2(client, binary)
        (root / "config.ini").write_text(f"[server]\nip=127.0.0.1\nport={port}\n")
        env["PATH"] = str(client.parent) + os.pathsep + env["PATH"]
        for index in range(args.clients):
            data = root / f"client-{index+1}"
            data.mkdir()
            child_env = dict(env, MYCHAT_DATA_DIR=str(data))
            process = subprocess.Popen([str(binary)], cwd=data, env=child_env)
            processes.append(process)
            print("Client", index+1, "PID", process.pid, flush=True)
        for process in processes:
            if process.wait():
                print("Client exited with error:", process.pid, process.returncode)
    finally:
        marker.unlink(missing_ok=True)
        if server:
            server.wait(timeout=10)


if __name__ == "__main__":
    main()
