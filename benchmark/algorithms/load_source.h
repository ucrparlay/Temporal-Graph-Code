#pragma once
#include <fstream>
#include <string>
#include <vector>
#include <iostream>
#include <stdexcept>
#include <sstream>

std::vector<uintV> LoadSourcesFromFile(const std::string& path, size_t limit = 0) {
    std::ifstream fin(path);
    if (!fin) {
        throw std::runtime_error("Failed to open sources file: " + path);
    }

    std::vector<uintV> sources;
    std::string line;

    while (std::getline(fin, line)) {
        if (line.empty() || line[0] == '#') continue;

        // allow either:
        //   src
        // or:
        //   src degree
        std::istringstream iss(line);
        uint64_t src64;
        if (!(iss >> src64)) continue;

        sources.push_back(static_cast<uintV>(src64));

        if (limit > 0 && sources.size() >= limit) break;
    }

    if (sources.empty()) {
        throw std::runtime_error("No valid sources loaded from: " + path);
    }

    return sources;
}