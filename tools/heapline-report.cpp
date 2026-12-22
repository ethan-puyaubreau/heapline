// SPDX-License-Identifier: Apache-2.0

/**
 * @file heapline-report.cpp
 * @brief Merge the per-process records written by heapline into a summary of
 * the job: peak heap per rank, per node and imbalance.
 */

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#ifndef HEAPLINE_VERSION
#define HEAPLINE_VERSION "unknown"
#endif

namespace {

namespace fs = std::filesystem;

/**
 * @brief Column names of a version 1 record, in order. Version 2 adds
 * complete at the end.
 */
const std::string kColumnsV1 =
    "rank,host,pid,job,elapsed_s,allocs,frees,peak_heap_bytes,"
    "peak_heap_time_s,live_heap_at_exit_bytes,vmhwm_bytes,"
    "vmrss_at_exit_bytes";
const std::string kColumns = kColumnsV1 + ",complete";

/**
 * @brief One process of the job, as read from its record.
 */
struct Process {
  long rank = -1;
  std::string host;
  long pid = 0;
  std::string job;
  double elapsed_s                  = 0;
  unsigned long long allocs         = 0;
  unsigned long long frees          = 0;
  long long peak_heap_bytes         = 0;
  double peak_heap_time_s           = 0;
  long long live_heap_at_exit_bytes = 0;
  long long vmhwm_bytes             = -1;
  long long vmrss_at_exit_bytes     = -1;
  bool complete = true;  ///< False for the last snapshot of a killed process.
  std::string values;    ///< Raw CSV values in version 2, kept for --csv.
  std::string file;      ///< Path of the record, kept for warnings.
};

/**
 * @brief Command-line options.
 */
struct Options {
  std::vector<std::string> inputs;
  std::string csv;
  std::string json;
  size_t top = 10;
  bool all   = false;
};

void warn(const std::string& message) {
  std::fprintf(stderr, "heapline-report: %s\n", message.c_str());
}

/**
 * @brief Read one line from @p in into @p line, without a trailing CR.
 */
bool read_line(std::istream& in, std::string& line) {
  if (!std::getline(in, line)) return false;
  if (!line.empty() && line.back() == '\r') line.pop_back();
  return true;
}

/**
 * @brief Split @p line at commas, keeping empty fields.
 */
std::vector<std::string> split(const std::string& line) {
  std::vector<std::string> fields;
  std::string field;
  std::istringstream in(line);
  while (std::getline(in, field, ',')) fields.push_back(field);
  if (!line.empty() && line.back() == ',') fields.emplace_back();
  return fields;
}

/**
 * @brief Parse all of @p text as a number; false on any leftover character.
 */
bool parse(const std::string& text, long long& value) {
  if (text.empty()) return false;
  char* end = nullptr;
  errno     = 0;
  value     = std::strtoll(text.c_str(), &end, 10);
  return errno == 0 && *end == '\0';
}

bool parse(const std::string& text, long& value) {
  long long wide = 0;
  if (!parse(text, wide)) return false;
  value = static_cast<long>(wide);
  return true;
}

bool parse(const std::string& text, unsigned long long& value) {
  if (text.empty() || text[0] == '-') return false;
  char* end = nullptr;
  errno     = 0;
  value     = std::strtoull(text.c_str(), &end, 10);
  return errno == 0 && *end == '\0';
}

bool parse(const std::string& text, double& value) {
  if (text.empty()) return false;
  char* end = nullptr;
  errno     = 0;
  value     = std::strtod(text.c_str(), &end);
  return errno == 0 && *end == '\0';
}

/**
 * @brief Read the record in @p path into @p process.
 *
 * A version 1 record is read as a complete version 2 record: version 1 has no
 * snapshots.
 *
 * @return An empty string on success, the reason of the failure otherwise.
 */
std::string read_record(const fs::path& path, Process& process) {
  std::ifstream in(path);
  if (!in) return "cannot be read";
  std::string tag;
  std::string columns;
  std::string values;
  if (!read_line(in, tag) || tag.rfind("# heapline ", 0) != 0)
    return "not a heapline record";
  const bool v1 = tag == "# heapline 1";
  if (!v1 && tag != "# heapline 2")
    return "unsupported format version " + tag.substr(11);
  if (!read_line(in, columns) || columns != (v1 ? kColumnsV1 : kColumns))
    return "unexpected columns";
  if (!read_line(in, values) || values.empty()) return "missing values";
  if (v1) values += ",1";
  std::vector<std::string> f = split(values);
  if (f.size() != 13)
    return "expected " + std::to_string(v1 ? 12 : 13) + " values, found " +
           std::to_string(f.size() - (v1 ? 1 : 0));
  if (f[12] != "0" && f[12] != "1") return "bad value in column complete";
  process.complete = f[12] == "1";

  static const char* const names[] = {"rank",
                                      "host",
                                      "pid",
                                      "job",
                                      "elapsed_s",
                                      "allocs",
                                      "frees",
                                      "peak_heap_bytes",
                                      "peak_heap_time_s",
                                      "live_heap_at_exit_bytes",
                                      "vmhwm_bytes",
                                      "vmrss_at_exit_bytes"};
  process.host                     = f[1];
  process.job                      = f[3];
  process.values                   = values;
  const bool ok[]                  = {parse(f[0], process.rank),
                                      true,
                                      parse(f[2], process.pid),
                                      true,
                                      parse(f[4], process.elapsed_s),
                                      parse(f[5], process.allocs),
                                      parse(f[6], process.frees),
                                      parse(f[7], process.peak_heap_bytes),
                                      parse(f[8], process.peak_heap_time_s),
                                      parse(f[9], process.live_heap_at_exit_bytes),
                                      parse(f[10], process.vmhwm_bytes),
                                      parse(f[11], process.vmrss_at_exit_bytes)};
  for (size_t i = 0; i < std::size(ok); ++i)
    if (!ok[i]) return std::string("bad value in column ") + names[i];
  return "";
}

/**
 * @brief Expand the directories of @p inputs into the .csv files they
 * contain, sorted by name. Other inputs are taken as files.
 */
std::vector<fs::path> collect(const std::vector<std::string>& inputs) {
  std::vector<fs::path> files;
  for (const auto& input : inputs) {
    std::error_code ec;
    if (!fs::is_directory(input, ec)) {
      files.emplace_back(input);
      continue;
    }
    std::vector<fs::path> found;
    for (const auto& entry : fs::directory_iterator(input, ec))
      if (entry.path().extension() == ".csv") found.push_back(entry.path());
    std::sort(found.begin(), found.end());
    files.insert(files.end(), found.begin(), found.end());
  }
  return files;
}

/**
 * @brief Format a byte count with a binary unit suffix, as the library does.
 */
std::string format_bytes(long long bytes) {
  static const char* const units[] = {"B", "KiB", "MiB", "GiB", "TiB"};
  auto value                       = static_cast<double>(bytes);
  size_t unit                      = 0;
  while ((value >= 1024.0 || value <= -1024.0) && unit + 1 < std::size(units)) {
    value /= 1024.0;
    ++unit;
  }
  char buf[32];
  if (unit == 0)
    std::snprintf(buf, sizeof(buf), "%lld B", bytes);
  else
    std::snprintf(buf, sizeof(buf), "%.1f %s", value, units[unit]);
  return buf;
}

/**
 * @brief Number of values join() prints before the ellipsis.
 */
constexpr size_t kListed = 20;

/**
 * @brief The first ranks between 0 and the highest rank seen that have no
 * record: one more than kListed at most, which is all join() needs.
 */
std::vector<long> missing_ranks(const std::vector<Process>& processes) {
  std::set<long> seen;
  for (const auto& p : processes)
    if (p.rank >= 0) seen.insert(p.rank);
  std::vector<long> missing;
  long previous = -1;
  for (const long rank : seen) {
    for (long r = previous + 1; r < rank && missing.size() <= kListed; ++r)
      missing.push_back(r);
    if (missing.size() > kListed) break;
    previous = rank;
  }
  return missing;
}

/**
 * @brief Comma-separated list of the first kListed values, then an ellipsis.
 */
template <typename T>
std::string join(const std::vector<T>& values) {
  std::ostringstream out;
  for (size_t i = 0; i < values.size() && i < kListed; ++i)
    out << (i ? ", " : "") << values[i];
  if (values.size() > kListed) out << ", ...";
  return out.str();
}

/**
 * @brief Warn about records that share a rank, as when a stale file of an
 * earlier run was left in the directory.
 */
void warn_duplicate_ranks(const std::vector<Process>& processes) {
  std::map<long, const Process*> first;
  for (const auto& p : processes) {
    if (p.rank < 0) continue;
    const auto [it, inserted] = first.emplace(p.rank, &p);
    if (!inserted)
      warn("duplicate rank " + std::to_string(p.rank) + " in " +
           it->second->file + " and " + p.file);
  }
}

/**
 * @brief Warn about the processes that left a snapshot rather than a record
 * written at exit: they were killed, by the OOM killer for instance, or ended
 * without running the library destructor. Ranks are listed, or the file when
 * the process had no rank.
 */
void warn_snapshots(const std::vector<Process>& processes) {
  std::vector<std::string> names;
  for (const auto& p : processes) {
    if (p.complete) continue;
    names.push_back(p.rank >= 0 ? "rank " + std::to_string(p.rank) : p.file);
    if (names.size() > kListed) break;
  }
  if (!names.empty())
    warn("no exit record for " + join(names) +
         " (killed?): figures from the last snapshot");
}

/**
 * @brief Warn when the records do not all carry the same job identifier.
 */
void warn_several_jobs(const std::vector<Process>& processes) {
  std::vector<std::string> jobs;
  for (const auto& p : processes) {
    if (p.job.empty() ||
        std::find(jobs.begin(), jobs.end(), p.job) != jobs.end())
      continue;
    jobs.push_back(p.job);
    if (jobs.size() > kListed) break;
  }
  if (jobs.size() > 1) warn("records from several jobs: " + join(jobs));
}

/**
 * @brief Ranks of one node.
 */
struct Node {
  size_t ranks          = 0;
  long long vmhwm_bytes = 0;     ///< Sum over the ranks whose VmHWM is known.
  bool vmhwm_known      = true;  ///< False when the VmHWM of a rank is not.
};

/**
 * @brief Figures of the whole job.
 */
struct Summary {
  std::map<std::string, Node> nodes;
  Process top;  ///< Process with the highest heap peak.
  long long median_bytes    = 0;
  long long min_bytes       = 0;
  double imbalance          = 0;   ///< Highest peak / mean peak.
  double longest_s          = 0;   ///< Elapsed time of the longest process.
  long long max_vmhwm_bytes = -1;  ///< -1 when no process knows its VmHWM.
};

/**
 * @brief Sort @p processes by decreasing heap peak and summarize them.
 * @p processes must not be empty.
 */
Summary summarize(std::vector<Process>& processes) {
  std::sort(processes.begin(), processes.end(),
            [](const Process& a, const Process& b) {
              if (a.peak_heap_bytes != b.peak_heap_bytes)
                return a.peak_heap_bytes > b.peak_heap_bytes;
              return a.rank < b.rank;
            });

  Summary s;
  long long total = 0;
  for (const auto& p : processes) {
    Node& node = s.nodes[p.host];
    ++node.ranks;
    if (p.vmhwm_bytes > 0) node.vmhwm_bytes += p.vmhwm_bytes;
    if (p.vmhwm_bytes < 0) node.vmhwm_known = false;
    s.longest_s       = std::max(s.longest_s, p.elapsed_s);
    s.max_vmhwm_bytes = std::max(s.max_vmhwm_bytes, p.vmhwm_bytes);
    total += p.peak_heap_bytes;
  }
  const size_t n    = processes.size();
  const auto peak   = [&](size_t i) { return processes[i].peak_heap_bytes; };
  s.top             = processes.front();
  s.median_bytes    = n % 2 ? peak(n / 2) : (peak(n / 2 - 1) + peak(n / 2)) / 2;
  s.min_bytes       = processes.back().peak_heap_bytes;
  const double mean = static_cast<double>(total) / n;
  s.imbalance       = mean > 0 ? s.top.peak_heap_bytes / mean : 0.0;
  return s;
}

/**
 * @brief Print the job summary, the per-node sums and the ranks with the
 * highest heap peak to stdout. @p processes is sorted by summarize().
 */
void print_report(const std::vector<Process>& processes, const Summary& s,
                  const Options& options) {
  size_t name_width = 1;
  for (const auto& entry : s.nodes)
    name_width = std::max(name_width, entry.first.size());
  const size_t n  = processes.size();
  const int names = static_cast<int>(name_width);
  const int hosts = static_cast<int>(std::max<size_t>(name_width, 4));

  std::printf("heapline-report: %zu %s on %zu %s, longest process %.1f s\n\n",
              n, n == 1 ? "rank" : "ranks", s.nodes.size(),
              s.nodes.size() == 1 ? "node" : "nodes", s.longest_s);
  std::printf("Peak heap\n");
  std::printf("  %-10s %s, rank %ld at %.1f s\n", "max",
              format_bytes(s.top.peak_heap_bytes).c_str(), s.top.rank,
              s.top.peak_heap_time_s);
  std::printf("  %-10s %s\n", "median", format_bytes(s.median_bytes).c_str());
  std::printf("  %-10s %s\n", "min", format_bytes(s.min_bytes).c_str());
  std::printf("  %-10s %.2f (max / mean)\n\n", "imbalance", s.imbalance);

  std::printf(
      "Per node, sum of VmHWM (an upper bound to compare with --mem)\n");
  for (const auto& [host, node] : s.nodes)
    std::printf("  %-*s  %zu %s  %s\n", names, host.c_str(), node.ranks,
                node.ranks == 1 ? "rank " : "ranks",
                format_bytes(node.vmhwm_bytes).c_str());

  const size_t shown = options.all ? n : std::min(options.top, n);
  std::printf("\nRanks by peak heap (%zu of %zu)\n", shown, n);
  std::printf("  %4s  %-*s  %10s  %6s  %10s  %s\n", "rank", hosts, "host",
              "peak heap", "at (s)", "VmHWM", "heap / VmHWM");
  for (size_t i = 0; i < shown; ++i) {
    const Process& p = processes[i];
    char ratio[16]   = "-";
    if (p.vmhwm_bytes > 0)
      std::snprintf(ratio, sizeof(ratio), "%.2f",
                    static_cast<double>(p.peak_heap_bytes) / p.vmhwm_bytes);
    std::printf(
        "  %4ld  %-*s  %10s  %6.1f  %10s  %s\n", p.rank, hosts, p.host.c_str(),
        format_bytes(p.peak_heap_bytes).c_str(), p.peak_heap_time_s,
        p.vmhwm_bytes >= 0 ? format_bytes(p.vmhwm_bytes).c_str() : "-", ratio);
  }

  std::printf(
      "\nSlurm: sacct MaxRSS is a per-task maximum sampled during the job. "
      "Compare it\nwith the largest VmHWM above, %s; a short peak can fall "
      "between samples.\n",
      s.max_vmhwm_bytes >= 0 ? format_bytes(s.max_vmhwm_bytes).c_str()
                             : "unknown");
}

/**
 * @brief Write the records of @p processes, sorted by rank, as one CSV file.
 */
bool write_csv(const std::string& path, std::vector<Process> processes) {
  std::sort(processes.begin(), processes.end(),
            [](const Process& a, const Process& b) {
              if (a.rank != b.rank) return a.rank < b.rank;
              if (a.host != b.host) return a.host < b.host;
              return a.pid < b.pid;
            });
  std::ofstream out(path);
  if (!out) return false;
  out << "# heapline 2\n" << kColumns << '\n';
  for (const auto& p : processes) out << p.values << '\n';
  return static_cast<bool>(out);
}

/**
 * @brief Quote @p text as a JSON string.
 */
std::string json_string(const std::string& text) {
  std::string out = "\"";
  for (const char c : text) {
    if (static_cast<unsigned char>(c) < 0x20) {
      char buf[8];
      std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
      out += buf;
      continue;
    }
    if (c == '"' || c == '\\') out += '\\';
    out += c;
  }
  return out + '"';
}

/**
 * @brief Format @p value for JSON, which has no infinity nor NaN.
 */
std::string json_number(double value) {
  if (!std::isfinite(value)) return "null";
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%.6g", value);
  return buf;
}

/**
 * @brief Write the figures of the job as one JSON object. The ranks are left
 * to --csv.
 *
 * @param skipped Number of input files that are not valid records.
 */
bool write_json(const std::string& path, const std::vector<Process>& processes,
                const Summary& s, size_t skipped) {
  std::set<long> ranks;
  size_t snapshots = 0;
  for (const auto& p : processes) {
    if (p.rank >= 0) ranks.insert(p.rank);
    if (!p.complete) ++snapshots;
  }
  const size_t missing =
      ranks.empty() ? 0
                    : static_cast<size_t>(*ranks.rbegin()) + 1 - ranks.size();

  std::ofstream out(path);
  if (!out) return false;
  out << "{\n  \"version\": 1,\n"
      << "  \"processes\": " << processes.size() << ",\n"
      << "  \"missing_ranks\": " << missing << ",\n"
      << "  \"snapshots\": " << snapshots << ",\n"
      << "  \"skipped_files\": " << skipped << ",\n"
      << "  \"longest_s\": " << json_number(s.longest_s) << ",\n"
      << "  \"peak_heap\": {\n"
      << "    \"max_bytes\": " << s.top.peak_heap_bytes << ",\n"
      << "    \"max_rank\": " << s.top.rank << ",\n"
      << "    \"max_time_s\": " << json_number(s.top.peak_heap_time_s) << ",\n"
      << "    \"median_bytes\": " << s.median_bytes << ",\n"
      << "    \"min_bytes\": " << s.min_bytes << ",\n"
      << "    \"imbalance\": " << json_number(s.imbalance) << "\n"
      << "  },\n  \"nodes\": [";
  const char* separator = "\n";
  for (const auto& [host, node] : s.nodes) {
    out << separator << "    {\"host\": " << json_string(host)
        << ", \"processes\": " << node.ranks << ", \"vmhwm_sum_bytes\": "
        << (node.vmhwm_known ? std::to_string(node.vmhwm_bytes) : "null")
        << '}';
    separator = ",\n";
  }
  out << "\n  ]\n}\n";
  out.close();
  return !out.fail();
}

void usage(std::FILE* out) {
  std::fprintf(out,
               "usage: heapline-report [--top N | --all] [--csv FILE] "
               "[--json FILE] RECORD_OR_DIR...\n"
               "Summarize the records written by heapline through "
               "HEAPLINE_OUTPUT.\n"
               "  --top N     list the N ranks with the highest heap peak "
               "(default 10)\n"
               "  --all       list every rank\n"
               "  --csv FILE  also write all records, sorted by rank, to "
               "FILE\n"
               "  --json FILE also write the figures of the job to FILE\n"
               "  --version   print the version and exit\n");
}

}  // namespace

int main(int argc, char** argv) {
  try {
    Options options;
    for (int i = 1; i < argc; ++i) {
      const std::string arg = argv[i];
      if (arg == "--version") {
        std::printf("heapline-report %s\n", HEAPLINE_VERSION);
        return 0;
      }
      if (arg == "--help" || arg == "-h") {
        usage(stdout);
        return 0;
      }
      if (arg == "--all") {
        options.all = true;
      } else if (arg == "--csv" && i + 1 < argc) {
        options.csv = argv[++i];
      } else if (arg == "--json" && i + 1 < argc) {
        options.json = argv[++i];
      } else if (arg == "--top" && i + 1 < argc) {
        long long top = 0;
        if (!parse(argv[++i], top) || top <= 0) {
          warn("--top expects a positive number");
          return 1;
        }
        options.top = static_cast<size_t>(top);
      } else if (!arg.empty() && arg[0] == '-') {
        usage(stderr);
        return 1;
      } else {
        options.inputs.push_back(arg);
      }
    }
    if (options.inputs.empty()) {
      usage(stderr);
      return 1;
    }

    std::vector<Process> processes;
    size_t skipped = 0;
    for (const auto& file : collect(options.inputs)) {
      Process process;
      process.file      = file.string();
      std::string error = read_record(file, process);
      if (error.empty()) {
        processes.push_back(std::move(process));
      } else {
        warn(file.string() + ": " + error);
        ++skipped;
      }
    }
    if (processes.empty()) {
      warn("no valid record");
      return 1;
    }
    std::vector<long> missing = missing_ranks(processes);
    if (!missing.empty())
      warn("missing ranks: " + join(missing) + " (killed or never started?)");
    warn_duplicate_ranks(processes);
    warn_snapshots(processes);
    warn_several_jobs(processes);
    const Summary summary = summarize(processes);
    print_report(processes, summary, options);
    if (!options.csv.empty() && !write_csv(options.csv, processes)) {
      warn("cannot write " + options.csv);
      return 1;
    }
    if (!options.json.empty() &&
        !write_json(options.json, processes, summary, skipped)) {
      warn("cannot write " + options.json);
      return 1;
    }
    return 0;
  } catch (const std::exception& e) {
    warn(std::string("error: ") + e.what());
    return 1;
  }
}
