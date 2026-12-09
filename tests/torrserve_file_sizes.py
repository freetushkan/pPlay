#!/usr/bin/env python3
"""Guard the right-aligned TorrServer size column in FilerItem."""

from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "src/filer/filer_item.cpp").read_text(encoding="utf-8")
header = (ROOT / "src/filer/filer_item.h").read_text(encoding="utf-8")

assert "c2d::Text *sizeInfo;" in header
assert 'sizeInfo = new Text("", main->getFontSize(Main::FontSize::Small)' in source
assert "networkIo->getDeviceType(file.path) == pplay::Io::DeviceType::TorrServe" in source
assert "static_cast<int64_t>(file.size)" in source
assert "pplay::TorrServe::getInfo(file.path, torrentInfo)" in source
assert "file.name == torrentInfo.title" in source
assert "torrentInfo.torrentSize" in source
assert "pplay::TorrServe::isAllFiles(file.path)" in source
assert "torrentInfo.filesSize" in source
assert "sizeInfo->setString(torrServeSize > 0 ? pplay::Utility::formatSize(torrServeSize) : \"\")" in source

layout_start = source.index("// From the right: size, then duration / arrow")
layout_end = source.index("float width = x - textX;", layout_start)
layout = source[layout_start:layout_end]
assert layout.index("sizeInfo->setPosition") < layout.index("info->setPosition")
assert layout.index("info->setPosition") < layout.index("check->setPosition")
assert "updateSavedMark(x)" in layout
print("PASS TorrServer sizes use cached metadata and render right of duration, viewed marks and save icon")
