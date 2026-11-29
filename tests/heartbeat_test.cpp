// crash::heartbeatStart (crash_report.hpp): the heartbeat file for a death that
// leaves nothing else. A boot line, then wall and main-loop clocks, trimmed.

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "crash_report.hpp"
#include "temp_folder.hpp"

static int failures = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                 \
        }                                                               \
    } while (0)

static std::vector<std::string> linesOf(const std::string& path) {
    std::vector<std::string> lines;
    if (FILE* f = std::fopen(path.c_str(), "r")) {
        char buffer[256];
        while (std::fgets(buffer, sizeof buffer, f)) {
            std::string line = buffer;
            while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();
            lines.push_back(line);
        }
        std::fclose(f);
    }
    return lines;
}

static void testLines() {
    const std::string folder = tempFolder("heartbeat");
    crash::alive();
    crash::heartbeatStart(folder, 5);
    std::this_thread::sleep_for(std::chrono::milliseconds(40));
    crash::heartbeatStop();
    std::this_thread::sleep_for(std::chrono::milliseconds(30)); // the thread ends at its next tick
    const std::vector<std::string> lines = linesOf(folder + "/heartbeat");
    CHECK(lines.size() >= 2 && lines[0] == "boot");
    unsigned long long wall = 0, alive = 0;
    for (std::size_t i = 1; i < lines.size(); ++i) CHECK(std::sscanf(lines[i].c_str(), "%llu %llu", &wall, &alive) == 2 && wall > 0 && alive > 0 && alive <= wall);
    crash::heartbeatStop();
}

static void testTrim() {
    const std::string folder = tempFolder("heartbeat-trim");
    {
        FILE* f = std::fopen((folder + "/heartbeat").c_str(), "w");
        CHECK(f != nullptr);
        for (int i = 0; i < 5000; ++i) std::fprintf(f, "%d %d\n", i, i);
        std::fclose(f);
    }
    crash::heartbeatStart(folder, 5);
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    crash::heartbeatStop();
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    const std::vector<std::string> lines = linesOf(folder + "/heartbeat");
    CHECK(lines.size() < 5000); // back to the lines kept, plus this run's
    CHECK(!lines.empty() && lines.back().find(' ') != std::string::npos);
    crash::heartbeatStop();
}

int main() {
    testLines();
    testTrim();
    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("all passed\n");
    return 0;
}
