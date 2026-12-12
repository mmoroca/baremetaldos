"""Extract the production Circle receive path used by the NE2000 Wi-Fi backend."""
import os
from pathlib import Path

root = Path(os.environ.get("CIRCLEHOME", "third_party/circle-stdlib/libs/circle"))
source = (root / "lib/net/linklayer.cpp").read_text()
def extract(start, end):
    return source[source.index(start):source.index(end, source.index(start))]
Path("build/ne2000-link.inc").write_text(
    extract("void CLinkLayer::Process (void)", "boolean CLinkLayer::Send (")
    + extract("void CLinkLayer::EnableGuestFrames (void)", "CNetBuffer *CLinkLayer::Receive (void)")
)
source = (root / "lib/net/netsubsystem.cpp").read_text()
Path("build/ne2000-subsystem.inc").write_text(
    extract("boolean CNetSubSystem::InitializeGuest (void)", "CNetConfig *CNetSubSystem::GetConfig (void)")
)
source = Path("src/platform/bare_ne2000.cpp").read_text()
Path("build/ne2000-backend.inc").write_text(
    extract("void BareNe2000Send (", "const char *BareNe2000Status ()")
)
