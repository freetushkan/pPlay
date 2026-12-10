#!/usr/bin/env python3
"""Guard source-provided network sizes and the Filer row layout."""

from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "src/filer/filer_item.cpp").read_text(encoding="utf-8")
header = (ROOT / "src/filer/filer_item.h").read_text(encoding="utf-8")
p2play = (ROOT / "src/net/p2play.cpp").read_text(encoding="utf-8")

assert "c2d::Text *sizeInfo;" in header
assert 'sizeInfo = new Text("", main->getFontSize(Main::FontSize::Small)' in source

# Use the size already supplied by each network listing (SMB, FTP, DLNA,
# WebDAV, TorrServer and P2Play). Do not add a per-row probe or directory walk.
assert "networkIo->getDeviceType(file.path) != pplay::Io::DeviceType::Local" in source
assert "uint64_t displayedSize = networkItem && file.size > 0 ? file.size : 0;" in source
assert 'sizeInfo->setString(displayedSize > 0 ? pplay::Utility::formatSize(displayedSize) : "")' in source
assert "getDirList(" not in source

# TorrServer root and [all files] totals remain backed by its in-memory metadata.
assert "pplay::TorrServe::getInfo(file.path, torrentInfo)" in source
assert "pplay::TorrServe::isAllFiles(file.path)" in source
assert "torrentInfo.torrentSize" in source
assert "torrentInfo.filesSize" in source

# P2Play listing rows retain each torrent's size from the library response.
get_dir_start = p2play.index("std::vector<c2d::Io::File> getDirList")
library_start = p2play.index("for (const auto &torrent : library)", get_dir_start)
library_end = p2play.index("return files;", library_start)
library_rows = p2play[library_start:library_end]
assert "static_cast<uint64_t>(std::max<int64_t>(0, torrent.size))" in library_rows
assert 'static_cast<uint64_t>(std::max<int64_t>(0, file.value("length", int64_t(0))))' in p2play[get_dir_start:library_start]

layout_start = source.index("// Keep the directory arrow to the right of its size")
layout_end = source.index("check->setPosition(x, getSize().y / 2);", layout_start)
layout = source[layout_start:layout_end]
directory_layout = layout[layout.index("if (directory)") : layout.index("} else {")]
file_layout = layout[layout.index("} else {") :]
assert directory_layout.index("info->setPosition") < directory_layout.index("sizeInfo->setPosition")
assert file_layout.index("sizeInfo->setPosition") < file_layout.index("info->setPosition")
assert "updateSavedMark(x)" in source
print("PASS network file sizes use listing metadata; directory arrows stay to the right of size labels")
