"""Explicit transport selection; no device discovery, pairing or connection."""

from dataclasses import dataclass
from ipaddress import IPv4Address, IPv4Network
import re


_PRIVATE_LAN = tuple(IPv4Network(x) for x in ("10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16"))
REDACTED_ENDPOINT = "<authorized-lan-endpoint>"
FIXTURE_PATH = "/sdcard/Movies/scrcpy-M1-20261223-a29e7f/scrcpy-M1-test-120.mp4"


def _tcp_port(value):
    if not isinstance(value, str) or not re.fullmatch(r"tcp:[1-9][0-9]{0,4}", value):
        return None
    port = int(value[4:])
    return port if port <= 65535 else None


def _allow_lan_words(words):
    # Constrain LAN setup to the existing synthetic workload. No general
    # shell facility, network setup, device listing, or input can be
    # requested through this helper. The runner owns the exact reverse
    # mapping and removes it only after its own no-rebind setup succeeds.
    if words in (("get-state",), ("shell", "dumpsys", "power"),
                 ("shell", "dumpsys", "window", "policy"),
                 ("shell", "test", "-f", FIXTURE_PATH)):
        return True
    if len(words) in (3, 4) and words[0] == "reverse":
        remote = _tcp_port(words[2])
        if remote is None or not 30000 <= remote < 46000:
            return False
        if words[1] == "--no-rebind" and len(words) == 4:
            return _tcp_port(words[3]) is not None
        return words[1] == "--remove" and len(words) == 3
    prefix = ("shell", "am", "start", "-W", "-a", "android.intent.action.VIEW", "-d")
    suffix = ("-p", "com.android.chrome", "-f", "0x10000000", "--ez", "create_new_tab", "true")
    if words[:len(prefix)] != prefix or words[len(prefix) + 1:] != suffix:
        return False
    url = words[len(prefix)]
    match = re.fullmatch(r"http://127\.0\.0\.1:([1-9][0-9]{0,4})/[0-9a-f]{36}/", url)
    return bool(match and 30000 <= int(match[1]) < 46000)


def validate_lan_endpoint(endpoint):
    # Require the exact, already-authorized ADB serial supplied by the
    # operator. For this same-LAN benchmark it must be RFC1918 IPv4:port,
    # not a DNS name, mDNS discovery request, implicit TCP selector, or USB
    # serial. This never contacts or scans the network.
    if not isinstance(endpoint, str):
        raise ValueError("B requires an explicit authorized private IPv4:port endpoint")
    match = re.fullmatch(r"([0-9]{1,3}(?:\.[0-9]{1,3}){3}):([1-9][0-9]{0,4})", endpoint)
    if not match:
        raise ValueError("B requires an explicit authorized private IPv4:port endpoint")
    try:
        address = IPv4Address(match[1])
    except ValueError:
        raise ValueError("B requires an explicit authorized private IPv4:port endpoint") from None
    if not any(address in network for network in _PRIVATE_LAN) or not 1 <= int(match[2]) <= 65535:
        raise ValueError("B requires an explicit authorized private IPv4:port endpoint")
    return endpoint


@dataclass(frozen=True, repr=False)
class CaptureTransport:
    """An exact private selector for execution, and a redacted one for reports."""

    case: str
    _endpoint: str | None = None

    def __post_init__(self):
        if self.case == "B":
            validate_lan_endpoint(self._endpoint)
        elif self._endpoint is not None:
            raise ValueError("LAN endpoint is only permitted for case B")

    @property
    def is_lan(self):
        return self.case == "B"

    @property
    def name(self):
        return "lan" if self.is_lan else "usb"

    @property
    def selector(self):
        return ("-s", self._endpoint) if self.is_lan else ("-d",)

    @property
    def public_selector(self):
        return ("-s", REDACTED_ENDPOINT) if self.is_lan else ("-d",)

    def adb_argv(self, adb, *words):
        # Only fixed benchmark operations are passed by the existing helpers.
        # Never offer adb pair/connect/tcpip or unselected device commands.
        if not words or words[0] not in ("get-state", "shell", "reverse"):
            raise ValueError("unsupported benchmark ADB operation")
        if self.is_lan and not _allow_lan_words(words):
            raise ValueError("unsupported LAN benchmark ADB operation")
        return [str(adb), *self.selector, *words]

    def __repr__(self):
        return f"CaptureTransport(case={self.case!r}, transport={self.name!r})"


def require_transport(case, transport=None):
    if transport is None:
        return CaptureTransport(case)
    if not isinstance(transport, CaptureTransport) or transport.case != case:
        raise ValueError("transport must match the requested case")
    return transport
