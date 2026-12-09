#!/usr/bin/env python3
"""Drive fcitx5 through its DBus frontend and check a JS translation commits."""

import argparse
import datetime
import os
import shutil
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path

import dbus
import dbus.mainloop.glib
from gi.repository import GLib

SERVICE = "org.fcitx.Fcitx5"
CONTROLLER = "/controller"
INPUT_METHOD = "/org/freedesktop/portal/inputmethod"
KEYCODES = {"d": 32, "a": 30, "t": 20, "e": 18, " ": 57}


def write_config(home: Path, sample_dir: Path):
    rime = home / ".local/share/fcitx5/rime"
    (rime / "js/utils").mkdir(parents=True)
    (rime / "default.yaml").write_text(
        'config_version: "1"\nschema_list:\n  - schema: smoke\n')
    (rime / "smoke.schema.yaml").write_text(
        "schema:\n"
        "  schema_id: smoke\n"
        "  name: fcitx JS smoke\n"
        "  version: \"1\"\n"
        "engine:\n"
        "  processors:\n"
        "    - speller\n"
        "    - selector\n"
        "    - navigator\n"
        "    - express_editor\n"
        "  segmentors:\n"
        "    - abc_segmentor\n"
        "    - fallback_segmentor\n"
        "  translators:\n"
        "    - js_translator@date_translator\n"
        "  filters:\n"
        "    - js_filter@e2e_filter\n"
        "    - uniquifier\n"
        "speller:\n"
        "  alphabet: \"abcdefghijklmnopqrstuvwxyz0123456789-\"\n")
    shutil.copy(sample_dir / "date_translator.js", rime / "js")
    shutil.copy(sample_dir / "utils/date.js", rime / "js/utils")
    (rime / "js/e2e_filter.js").write_text(
        "export function create() {\n"
        "    return {\n"
        "        *filter(translation) {\n"
        "            for (const candidate of translation) {\n"
        "                yield candidate.with({ text: candidate.text + \"!\" });\n"
        "            }\n"
        "        },\n"
        "    };\n"
        "}\n")
    conf = home / ".config/fcitx5"
    conf.mkdir(parents=True)
    (conf / "profile").write_text(
        "[Groups/0]\n"
        "Name=Default\n"
        "Default Layout=us\n"
        "DefaultIM=rime\n\n"
        "[Groups/0/Items/0]\n"
        "Name=keyboard-us\n\n"
        "[Groups/0/Items/1]\n"
        "Name=rime\n\n"
        "[GroupOrder]\n"
        "0=Default\n")


class Session:
    def __init__(self, bus):
        self.bus = bus
        self.commits = []

    def pump(self, seconds=0.2):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            while GLib.MainContext.default().iteration(False):
                pass
            time.sleep(0.005)

    def wait(self, predicate, description, timeout=10.0):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            if predicate():
                return
            self.pump(0.1)
        raise RuntimeError(f"timed out waiting for {description}")

    def connect(self):
        self.im = self.bus.get_object(SERVICE, INPUT_METHOD)
        self.controller = self.bus.get_object(SERVICE, CONTROLLER)

    def open_context(self):
        path = self.im.CreateInputContext(
            [], dbus_interface="org.fcitx.Fcitx.InputMethod1", timeout=10)[0]
        self.context = self.bus.get_object(SERVICE, str(path))
        self.context.connect_to_signal(
            "CommitString", self.on_commit,
            dbus_interface="org.fcitx.Fcitx.InputContext1")

    def on_commit(self, text):
        self.commits.append(str(text))

    def current_im(self):
        return str(self.controller.CurrentInputMethod(
            dbus_interface="org.fcitx.Fcitx.Controller1"))

    def key(self, text):
        for char in text:
            result = self.context.ProcessKeyEvent(
                ord(char), KEYCODES[char], 0, False, 0,
                dbus_interface="org.fcitx.Fcitx.InputContext1")
            if not result:
                raise RuntimeError(f"fcitx did not accept key {char!r}")
            self.pump(0.2)


def wait_for_service(bus, process, log_path):
    deadline = time.monotonic() + 15
    while time.monotonic() < deadline:
        if process.poll() is not None:
            raise RuntimeError(
                f"fcitx5 exited with {process.returncode}:\n"
                f"{log_path.read_text()[-4000:]}")
        if bus.name_has_owner(SERVICE):
            return
        time.sleep(0.2)
    raise RuntimeError("fcitx5 did not appear on the session bus")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", type=Path, default=Path("build"))
    parser.add_argument("--sample-dir", type=Path,
                        default=Path(__file__).resolve().parent.parent / "sample/js")
    args = parser.parse_args()

    build = args.build.resolve()
    libdir = build / "lib"
    if not any(libdir.glob("librime.so.1*")):
        raise SystemExit(f"no shared librime in {libdir}")
    if not (args.sample_dir / "date_translator.js").exists():
        raise SystemExit(f"no date_translator.js in {args.sample_dir}")

    with tempfile.TemporaryDirectory(prefix="fcitx5-js-smoke-") as tmp:
        home = Path(tmp) / "home"
        home.mkdir()
        write_config(home, args.sample_dir)
        env = os.environ.copy()
        env.update({
            "HOME": str(home),
            "XDG_CONFIG_HOME": str(home / ".config"),
            "XDG_DATA_HOME": str(home / ".local/share"),
            "LD_LIBRARY_PATH": str(libdir) + ":" + env.get("LD_LIBRARY_PATH", ""),
            "DISPLAY": "",
            "WAYLAND_DISPLAY": "",
        })
        log_path = Path(tmp) / "fcitx5.log"
        log = log_path.open("w")
        process = subprocess.Popen(
            ["fcitx5", "--disable=all", "--enable=keyboard,dbus,dbusfrontend,rime",
             "--verbose=default=5"],
            env=env, stdout=log, stderr=subprocess.STDOUT)
        session = None
        try:
            mainloop = dbus.mainloop.glib.DBusGMainLoop(set_as_default=True)
            bus = dbus.SessionBus(private=True, mainloop=mainloop)
            wait_for_service(bus, process, log_path)
            session = Session(bus)
            session.connect()
            session.open_context()
            session.context.FocusIn(
                dbus_interface="org.fcitx.Fcitx.InputContext1")
            session.pump(0.5)
            session.controller.SetCurrentIM(
                "rime", dbus_interface="org.fcitx.Fcitx.Controller1")
            session.wait(lambda: session.current_im() == "rime",
                         "rime input method")
            session.pump(2.0)

            maps = Path(f"/proc/{process.pid}/maps").read_text()
            if str(libdir) not in maps:
                raise RuntimeError(f"fcitx5 did not load {libdir}/librime")

            session.key("date")
            session.context.ProcessKeyEvent(
                ord(" "), KEYCODES[" "], 0, False, 0,
                dbus_interface="org.fcitx.Fcitx.InputContext1")
            session.wait(lambda: bool(session.commits), "commit")
            expected = datetime.date.today().isoformat() + "!"
            if session.commits != [expected]:
                raise RuntimeError(
                    f"commits {session.commits}, expected [{expected!r}]")
            print("fcitx5-smoke: ok")
        except Exception:
            print("--- fcitx5 log ---", file=sys.stderr)
            print(log_path.read_text()[-8000:], file=sys.stderr)
            raise
        finally:
            if session is not None:
                try:
                    session.context.DestroyIC(
                        dbus_interface="org.fcitx.Fcitx.InputContext1")
                except dbus.DBusException:
                    pass
            process.send_signal(signal.SIGTERM)
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                process.kill()
            log.close()


if __name__ == "__main__":
    main()
