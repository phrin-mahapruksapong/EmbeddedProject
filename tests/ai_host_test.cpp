// Host test: feed a session CSV through the SAME C++ feature + model code that runs
// on the gateway and print SAFE/WATCH/DANGER probabilities per 5 s window.
// tests/run_host_test.sh compares them with the Python implementation.
#include <Arduino.h>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <map>
#include <algorithm>
#include "../gateway/ai.h"

int main(int argc, char **argv) {
  if (argc < 2) { std::printf("usage: ai_host_test session.csv\n"); return 1; }
  std::ifstream f(argv[1]);
  std::string line;
  std::getline(f, line);
  std::vector<std::string> hdr; { std::stringstream ss(line); std::string c; while (std::getline(ss, c, ',')) hdr.push_back(c); }
  std::map<std::string, int> col; for (size_t i = 0; i < hdr.size(); i++) col[hdr[i]] = i;
  std::vector<std::vector<std::string>> rows;
  while (std::getline(f, line)) { std::vector<std::string> r; std::stringstream ss(line); std::string c; while (std::getline(ss, c, ',')) r.push_back(c); rows.push_back(r); }
  // MQ-2 baseline exactly like tools/stoveguard_features.py (median of first 60 rows)
  std::vector<double> first; for (size_t i = 0; i < rows.size() && i < 60; i++) first.push_back(std::stod(rows[i][col["mq2"]]));
  std::sort(first.begin(), first.end());
  double base = first[first.size() / 2];
  static FeatureRing ring;
  for (size_t i = 0; i < rows.size(); i++) {
    auto &r = rows[i];
    pushFeatureRow(ring, std::stof(r[col["pan_t"]]), std::stof(r[col["room_t"]]), std::stoi(r[col["flame"]]),
                   std::stof(r[col["idle_min"]]), (float)(std::stod(r[col["mq2"]]) / base));
    size_t end = i + 1;
    if (end >= WINDOW && (end - WINDOW) % 5 == 0) {
      float p[3]; classify(ring, p);
      std::printf("%zu,%.6f,%.6f,%.6f\n", end, p[0], p[1], p[2]);
    }
  }
}
