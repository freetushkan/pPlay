#!/usr/bin/env python3
"""Apply or verify the pPlay-owned compact MediaMesh tags API change."""

from __future__ import annotations

import argparse
from pathlib import Path
import sys


def replace_once(path: Path, text: str, old: str, new: str) -> str:
    count = text.count(old)
    if count != 1:
        raise RuntimeError(f"{path}: expected one anchor, found {count}")
    return text.replace(old, new, 1)


def apply(core: Path, check_only: bool) -> None:
    mesh_h = core / "src/core/mesh.hpp"
    mesh_cpp = core / "src/core/mesh.cpp"
    api_cpp = core / "src/core/api_catalog.cpp"
    paths = (mesh_h, mesh_cpp, api_cpp)
    for path in paths:
        if not path.is_file():
            raise RuntimeError(f"missing expected P2Play core file: {path}")

    markers = (
        "std::vector<std::string> tags(size_t limit) const;",
        "mutable bool m_tagCacheReady = false;",
        "std::vector<std::string> Mesh::tags(size_t limit) const {",
        'if (get && n == 3 && at(2) == "tags")',
    )
    contents = [path.read_text(encoding="utf-8") for path in paths]
    marker_present = [
        markers[0] in contents[0],
        markers[1] in contents[0],
        markers[2] in contents[1],
        markers[3] in contents[2],
    ]

    if all(marker_present):
        return

    # Newer P2Play revisions implement the compact tags endpoint natively. Do not
    # mistake that complete API for a partially applied pPlay compatibility patch:
    # the native Mesh::tags() intentionally has no legacy limit/cache signature.
    native_tags = (
        "std::vector<std::string> tags() const;" in contents[0]
        and "std::vector<std::string> Mesh::tags() const {" in contents[1]
        and markers[3] in contents[2]
    )
    if native_tags:
        return

    if check_only:
        missing = [markers[i] for i, found in enumerate(marker_present) if not found]
        raise RuntimeError("compact tags patch is not applied; missing markers: " + ", ".join(missing))
    if any(marker_present):
        raise RuntimeError("partial compact tags patch detected; refusing to modify the core")

    header = contents[0]
    header = replace_once(
        mesh_h,
        header,
        """        std::vector<MeshRecord> search(const std::string &query, const std::string &tag, size_t limit,
                                        const std::set<std::string> &lists = {}) const;
        bool record(const std::string &ih, MeshRecord &out) const;
""",
        """        std::vector<MeshRecord> search(const std::string &query, const std::string &tag, size_t limit,
                                        const std::set<std::string> &lists = {}) const;
        std::vector<std::string> tags(size_t limit) const;
        bool record(const std::string &ih, MeshRecord &out) const;
""",
    )
    header = replace_once(
        mesh_h,
        header,
        """        std::map<std::string, Loaded> m_lists;
        std::map<std::string, MeshRecord> m_index;
        bool m_cacheRecordsInMemory = true;
""",
        """        std::map<std::string, Loaded> m_lists;
        std::map<std::string, MeshRecord> m_index;
        bool m_cacheRecordsInMemory = true;
        mutable bool m_tagCacheReady = false;
        mutable std::vector<std::string> m_tagCache;
        unsigned long long m_tagCacheGeneration = 0;
""",
    )

    source = contents[1]
    source = replace_once(
        mesh_cpp,
        source,
        """    void Mesh::rebuild() {
        m_index.clear();
""",
        """    void Mesh::rebuild() {
        ++m_tagCacheGeneration;
        m_tagCacheReady = false;
        m_tagCache.clear();
        m_index.clear();
""",
    )
    method = """    std::vector<std::string> Mesh::tags(size_t limit) const {
        static constexpr size_t kMaxCatalogTags = 4096;
        if (limit == 0) return {};
        for (;;) {
            std::map<std::string, std::string> unique;
            std::vector<std::string> keys;
            unsigned long long generation = 0;
            bool cacheEnabled = true;
            auto addTag = [&](const std::string &tag) {
                const std::string folded = meshFold(tag);
                if (folded.empty()) return;
                unique.emplace(folded, tag);
                if (unique.size() > kMaxCatalogTags) {
                    auto last = unique.end();
                    --last;
                    unique.erase(last);
                }
            };
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                if (m_tagCacheReady) {
                    const size_t count = std::min(limit, m_tagCache.size());
                    return std::vector<std::string>(m_tagCache.begin(), m_tagCache.begin() + count);
                }
                generation = m_tagCacheGeneration;
                cacheEnabled = m_cacheRecordsInMemory;
                if (cacheEnabled) {
                    for (const auto &entry : m_index)
                        for (const auto &tag : entry.second.tags) addTag(tag);
                } else {
                    for (const auto &entry : m_lists) keys.push_back(entry.first);
                }
            }
            if (!cacheEnabled) {
                // Stream one signed list at a time. The predicate collects only tags
                // and rejects each record from the temporary record map, keeping memory
                // proportional to the bounded unique-tag set instead of the catalog.
                for (const std::string &pk : keys) {
                    Loaded loaded;
                    const std::string error = read(listDir(pk), loaded, nullptr, nullptr, true, true,
                        [&](const MeshRecord &record) {
                            for (const auto &tag : record.tags) addTag(tag);
                            return false;
                        });
                    if (!error.empty() && m_log) m_log("[Mesh] tags skipped " + pk + ": " + error);
                }
            }
            std::vector<std::string> collected;
            collected.reserve(unique.size());
            for (const auto &entry : unique) collected.push_back(entry.second);
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                if (generation != m_tagCacheGeneration) continue;
                if (!m_tagCacheReady) {
                    m_tagCache = std::move(collected);
                    m_tagCacheReady = true;
                }
                const size_t count = std::min(limit, m_tagCache.size());
                return std::vector<std::string>(m_tagCache.begin(), m_tagCache.begin() + count);
            }
        }
    }

"""
    source = replace_once(
        mesh_cpp,
        source,
        """    bool Mesh::record(const std::string &ih, MeshRecord &out) const {
""",
        method + """    bool Mesh::record(const std::string &ih, MeshRecord &out) const {
""",
    )

    api = contents[2]
    api = replace_once(
        api_cpp,
        api,
        """            if (get && n == 3 && at(2) == "search") {
""",
        """            if (get && n == 3 && at(2) == "tags") {
                json tags = json::array();
                for (const auto &tag : m_mesh.tags(4096)) tags.push_back(tag);
                res.json(200, json{{"tags", tags}}.dump());
                return;
            }
            if (get && n == 3 && at(2) == "search") {
""",
    )

    mesh_h.write_text(header, encoding="utf-8")
    mesh_cpp.write_text(source, encoding="utf-8")
    api_cpp.write_text(api, encoding="utf-8")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--check", action="store_true", help="verify the core is already patched")
    parser.add_argument("core", type=Path)
    args = parser.parse_args()
    try:
        apply(args.core.resolve(), args.check)
    except Exception as error:  # noqa: BLE001 - command-line diagnostic
        print(f"catalog tags patch: {error}", file=sys.stderr)
        return 1
    print("P2Play catalog tags patch: verified" if args.check else "P2Play catalog tags patch: applied")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
