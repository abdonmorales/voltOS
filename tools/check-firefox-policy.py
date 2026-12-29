#!/usr/bin/env python3
"""Start Firefox with a new profile and check that telemetry is off in it.

Asks the running browser, over Marionette, for the settings that
packages/opensun-branding/firefox-policies.json turns off.  This also catches
a policy file that Firefox does not read, or a policy that a newer Firefox
has renamed.  Sponsored shortcuts and address-bar suggestions are not checked:
they read as off here without the policy too.  Usage: check-firefox-policy.py [firefox]; smoke-qemu.sh runs it
on the installed system.
"""
import json
import os
import socket
import subprocess
import sys
import tempfile
import time

# setting: locked (the user cannot turn it back on in Settings)
WANT_OFF = {
    "datareporting.healthreport.uploadEnabled": True,
    "datareporting.policy.dataSubmissionEnabled": True,
    "datareporting.usage.uploadEnabled": True,
    "toolkit.telemetry.archive.enabled": True,
    "browser.newtabpage.activity-stream.showSponsored": False,
    "browser.newtabpage.activity-stream.telemetry.privatePing.enabled": False,
    "browser.urlbar.quicksuggest.online.enabled": False,
    "browser.tabs.crashReporting.sendReport": False,
}
SCRIPT = """
const out = {prefs: {}, status: Services.policies.status,
             studies: Services.policies.isAllowed("Shield"),
             rollouts: Services.policies.isAllowed("NimbusRollouts")};
for (const p of arguments[0]) {
  out.prefs[p] = [Services.prefs.getBoolPref(p, null), Services.prefs.prefIsLocked(p)];
}
return out;
"""
START_WAIT = 180


def receive(stream):
    size = b""
    while (c := stream.read(1)) != b":":
        if not c:
            raise EOFError("Firefox closed the connection")
        size += c
    return json.loads(stream.read(int(size)))


def connect(port, process):
    deadline = time.monotonic() + START_WAIT
    while True:
        try:
            return socket.create_connection(("127.0.0.1", port), timeout=60)
        except OSError:
            if process.poll() is not None:
                sys.exit(f"Firefox exited with status {process.returncode}")
            if time.monotonic() > deadline:
                sys.exit("Firefox did not start")
            time.sleep(1)


def main():
    firefox = sys.argv[1] if len(sys.argv) > 1 else "firefox"
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as profile:
        with open(f"{profile}/user.js", "w") as f:
            f.write(f'user_pref("marionette.port", {port});\n')
        process = subprocess.Popen(
            [firefox, "--headless", "--no-remote", "--profile", profile,
             "--marionette", "about:blank"],
            env={**os.environ, "MOZ_REMOTE_ALLOW_SYSTEM_ACCESS": "1"},
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            stream = connect(port, process).makefile("rwb")
            receive(stream)

            def call(n, name, params):
                data = json.dumps([0, n, name, params]).encode()
                stream.write(b"%d:%s" % (len(data), data))
                stream.flush()
                _, _, error, result = receive(stream)
                if error:
                    sys.exit(f"{name}: {error}")
                return result

            call(1, "WebDriver:NewSession", {})
            call(2, "Marionette:SetContext", {"value": "chrome"})
            got = call(3, "WebDriver:ExecuteScript",
                       {"script": SCRIPT, "args": [list(WANT_OFF)]})["value"]
        finally:
            process.terminate()
            try:
                process.wait(30)
            except subprocess.TimeoutExpired:
                process.kill()

    bad = [f"{p}: value {got['prefs'][p][0]}, locked {got['prefs'][p][1]}"
           for p, locked in WANT_OFF.items()
           if got["prefs"][p][0] is not False or (locked and not got["prefs"][p][1])]
    if got["studies"]:
        bad.append("studies are allowed")
    if got["rollouts"]:
        bad.append("Mozilla can change settings remotely (rollouts)")
    if bad:
        sys.exit("Firefox telemetry is not off (policy status %s):\n  %s"
                 % (got["status"], "\n  ".join(bad)))
    print("FIREFOX_TELEMETRY_OFF")


if __name__ == "__main__":
    main()
