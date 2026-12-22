add_executable(alloc_pattern alloc_pattern.cpp)
target_include_directories(alloc_pattern PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(alloc_pattern PRIVATE ${CMAKE_DL_LIBS})
# Keep the compiler from folding the allocation calls under test.
target_compile_options(alloc_pattern PRIVATE -fno-builtin)

add_test(NAME alloc_pattern COMMAND alloc_pattern)
set_tests_properties(alloc_pattern PROPERTIES
                     ENVIRONMENT LD_PRELOAD=$<TARGET_FILE:heapline>)

# Each entry point on its own, with exact counts and byte changes.
add_executable(alloc_functions alloc_functions.cpp)
target_include_directories(alloc_functions PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(alloc_functions PRIVATE ${CMAKE_DL_LIBS})
target_compile_options(alloc_functions PRIVATE -fno-builtin)
add_test(NAME alloc_functions COMMAND alloc_functions)
set_tests_properties(alloc_functions PROPERTIES
                     ENVIRONMENT LD_PRELOAD=$<TARGET_FILE:heapline>)

add_executable(alloc_threads alloc_threads.cpp)
target_include_directories(alloc_threads PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(alloc_threads PRIVATE ${CMAKE_DL_LIBS} Threads::Threads)
target_compile_options(alloc_threads PRIVATE -fno-builtin)
add_test(NAME alloc_threads COMMAND alloc_threads)
# The test reserves 4 GiB of address space, and skips itself when it cannot.
set_tests_properties(alloc_threads PROPERTIES
                     ENVIRONMENT LD_PRELOAD=$<TARGET_FILE:heapline>
                     SKIP_RETURN_CODE 77)

# A forked child that starts a thread must not hang on the registry of the
# parent's threads, and it must hold the counts of its parent once.
add_executable(fork_child fork_child.cpp)
target_include_directories(fork_child PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(fork_child PRIVATE ${CMAKE_DL_LIBS} Threads::Threads)
target_compile_options(fork_child PRIVATE -fno-builtin)
add_test(NAME fork_child COMMAND fork_child)
set_tests_properties(fork_child PROPERTIES
                     ENVIRONMENT LD_PRELOAD=$<TARGET_FILE:heapline>
                     TIMEOUT 30)

# A thread that keeps its counters after its exit stays counted when its stack
# is reused. The test skips itself when glibc does not reuse the stack.
add_executable(stale_thread stale_thread.cpp)
target_include_directories(stale_thread PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(stale_thread PRIVATE ${CMAKE_DL_LIBS} Threads::Threads)
target_compile_options(stale_thread PRIVATE -fno-builtin)
add_test(NAME stale_thread
         COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/check_stale_thread.sh
                 $<TARGET_FILE:heapline> $<TARGET_FILE:stale_thread>)
set_tests_properties(stale_thread PROPERTIES TIMEOUT 30 SKIP_RETURN_CODE 77)

# With several threads, the peak stays within its documented bound and never
# decreases. The tests reserve 1 GiB of address space, and skip themselves when
# they cannot.
add_executable(peak_threads peak_threads.cpp)
target_include_directories(peak_threads PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(peak_threads PRIVATE ${CMAKE_DL_LIBS} Threads::Threads)
target_compile_options(peak_threads PRIVATE -fno-builtin)
foreach(mode bound monotonic)
  add_test(NAME peak_threads_${mode} COMMAND peak_threads ${mode})
  set_tests_properties(peak_threads_${mode} PROPERTIES
                       ENVIRONMENT LD_PRELOAD=$<TARGET_FILE:heapline>
                       TIMEOUT 30
                       SKIP_RETURN_CODE 77)
endforeach()

# The library depends on the C library only, so it loads without libstdc++.
add_test(NAME library_dependencies
         COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/check_dependencies.sh
                 $<TARGET_FILE:heapline>)
set_tests_properties(library_dependencies PROPERTIES SKIP_RETURN_CODE 77)

set(check_record ${CMAKE_CURRENT_SOURCE_DIR}/check_record.sh)
set(lib $<TARGET_FILE:heapline>)
set(prog $<TARGET_FILE:alloc_pattern>)
add_test(NAME record_no_rank COMMAND sh ${check_record} ${lib} ${prog} -1)
add_test(NAME record_slurm_rank
         COMMAND sh ${check_record} ${lib} ${prog} 3 SLURM_PROCID=3)
add_test(NAME record_ompi_rank
         COMMAND sh ${check_record} ${lib} ${prog} 5 OMPI_COMM_WORLD_RANK=5)
add_test(NAME record_rank_priority
         COMMAND sh ${check_record} ${lib} ${prog} 5
                 OMPI_COMM_WORLD_RANK=5 SLURM_PROCID=3)

# When the file cannot be opened, the record goes to stderr.
add_test(NAME record_fallback
         COMMAND sh -c "LD_PRELOAD=\"$1\" \
           HEAPLINE_OUTPUT=/nonexistent/dir/record.csv \"$2\" 2>&1 \
           | grep -q '^# heapline 2$'"
                 sh ${lib} ${prog})

# A process killed with SIGKILL leaves its last snapshot, unless snapshots are
# off.
add_executable(killed killed.cpp)
target_compile_options(killed PRIVATE -fno-builtin)
foreach(mode on off)
  add_test(NAME killed_snapshot_${mode}
           COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/check_killed.sh ${lib}
                   $<TARGET_FILE:killed> ${mode})
endforeach()

# A snapshot whose file cannot be opened leaves errno as it was.
add_executable(snapshot_errno snapshot_errno.cpp)
target_compile_options(snapshot_errno PRIVATE -fno-builtin)
add_test(NAME snapshot_errno COMMAND snapshot_errno)
set_tests_properties(snapshot_errno PROPERTIES
                     ENVIRONMENT "LD_PRELOAD=${lib};HEAPLINE_OUTPUT=/nonexistent/dir/record.csv")

# A snapshot never writes into a file that took the number of its descriptor.
add_executable(snapshot_fd snapshot_fd.cpp)
target_compile_options(snapshot_fd PRIVATE -fno-builtin)
add_test(NAME snapshot_fd
         COMMAND snapshot_fd ${CMAKE_CURRENT_BINARY_DIR}/snapshot_fd.own)
set_tests_properties(snapshot_fd PROPERTIES
                     ENVIRONMENT "LD_PRELOAD=${lib};HEAPLINE_OUTPUT=${CMAKE_CURRENT_BINARY_DIR}/snapshot_fd.csv"
                     SKIP_RETURN_CODE 77)

# The heap peak is reached at the start or one second in, and the record must
# say so.
add_executable(peak_time peak_time.cpp)
target_compile_options(peak_time PRIVATE -fno-builtin)
set(check_peak_time ${CMAKE_CURRENT_SOURCE_DIR}/check_peak_time.sh)
add_test(NAME peak_time_early
         COMMAND sh ${check_peak_time} ${lib} $<TARGET_FILE:peak_time> early)
add_test(NAME peak_time_late
         COMMAND sh ${check_peak_time} ${lib} $<TARGET_FILE:peak_time> late)

# Four threads reach the peak at the start and exit holding their blocks one
# and a half seconds later: folding the bytes they held back must not move the
# time of the peak.
add_executable(peak_time_threads peak_time_threads.cpp)
target_link_libraries(peak_time_threads PRIVATE Threads::Threads)
target_compile_options(peak_time_threads PRIVATE -fno-builtin)
add_test(NAME peak_time_threads
         COMMAND sh ${check_peak_time} ${lib}
                 $<TARGET_FILE:peak_time_threads> threads)
set_tests_properties(peak_time_threads PROPERTIES TIMEOUT 30)

# The library built into the test under ThreadSanitizer, with its entry points
# renamed: TSan cannot check it while it replaces malloc. The other targets are
# built without TSan.
if(HEAPLINE_ENABLE_TSAN)
  add_executable(tsan_stress tsan_stress.cpp
                 ${PROJECT_SOURCE_DIR}/src/heapline.cpp
                 ${PROJECT_SOURCE_DIR}/src/record.cpp)
  target_include_directories(tsan_stress PRIVATE ${PROJECT_SOURCE_DIR}/include
                                                 ${PROJECT_SOURCE_DIR}/src)
  target_compile_definitions(tsan_stress PRIVATE HEAPLINE_TEST_ENTRY_POINTS)
  target_compile_options(tsan_stress PRIVATE -fsanitize=thread)
  target_link_options(tsan_stress PRIVATE -fsanitize=thread)
  target_link_libraries(tsan_stress PRIVATE ${CMAKE_DL_LIBS} Threads::Threads)
  add_test(NAME tsan_stress COMMAND tsan_stress)
  # With HEAPLINE_OUTPUT set, the peaks of the threads and of the reader write
  # snapshots of the record.
  set_tests_properties(tsan_stress PROPERTIES
                       ENVIRONMENT "TSAN_OPTIONS=halt_on_error=1;HEAPLINE_OUTPUT=${CMAKE_CURRENT_BINARY_DIR}/tsan_stress.csv"
                       TIMEOUT 120)
endif()

# Pure helpers of the library, tested without preloading it.
add_executable(record_test record_test.cpp ${PROJECT_SOURCE_DIR}/src/record.cpp)
target_include_directories(record_test PRIVATE ${PROJECT_SOURCE_DIR}/src)
add_test(NAME record COMMAND record_test)

set(report $<TARGET_FILE:heapline-report>)
set(data ${CMAKE_CURRENT_SOURCE_DIR}/data)
# heapline-report is a position independent executable.
add_test(NAME report_pie
         COMMAND sh -c "command -v readelf >/dev/null || exit 77; \
           LC_ALL=C readelf -h \"$1\" | grep -q 'Type: *DYN'"
                 sh ${report})
set_tests_properties(report_pie PROPERTIES SKIP_RETURN_CODE 77)
# The manual page renders without warnings.
add_test(NAME man_page
         COMMAND sh -c "command -v groff >/dev/null || exit 77; \
           groff -man -ww -z \"$1\" 2>&1 | grep . && exit 1; exit 0"
                 sh ${PROJECT_BINARY_DIR}/heapline-report.1)
set_tests_properties(man_page PROPERTIES SKIP_RETURN_CODE 77)
add_test(NAME report_job
         COMMAND sh -c "\"$1\" \"$2/job\" | diff -u \"$2/job.expected\" -"
                 sh ${report} ${data})
add_test(NAME report_bad_version
         COMMAND sh -c "! \"$1\" \"$2/bad-version\" 2>bad_version.err \
           && grep -q 'unsupported format version 3' bad_version.err \
           && grep -q 'no valid record' bad_version.err"
                 sh ${report} ${data})
add_test(NAME report_truncated
         COMMAND sh -c "\"$1\" \"$2/truncated\" >/dev/null 2>truncated.err \
           && grep -q 'missing values' truncated.err"
                 sh ${report} ${data})
add_test(NAME report_missing_rank
         COMMAND sh -c "\"$1\" \"$2/missing-rank\" >/dev/null \
           2>missing_rank.err && grep -q 'missing ranks: 2 ' missing_rank.err"
                 sh ${report} ${data})
add_test(NAME report_top
         COMMAND sh -c "\"$1\" --top 2 \"$2/job\" >top.out \
           && grep -q '^Ranks by peak heap (2 of 4)$' top.out \
           && test $(grep -c '^ *[0-9]  node-' top.out) -eq 2"
                 sh ${report} ${data})
add_test(NAME report_all
         COMMAND sh -c "\"$1\" --top 1 --all \"$2/job\" \
           | grep -q '^Ranks by peak heap (4 of 4)$'"
                 sh ${report} ${data})
add_test(NAME report_csv
         COMMAND sh -c "\"$1\" --csv merged.csv \"$2/job\" >/dev/null \
           && diff -u \"$2/job.merged.csv\" merged.csv"
                 sh ${report} ${data})
add_test(NAME report_json
         COMMAND sh -c "\"$1\" --json job.json \"$2/job\" >/dev/null \
           && diff -u \"$2/job.expected.json\" job.json"
                 sh ${report} ${data})
# A lost rank, a snapshot, an empty file, a host name to escape and figures
# that are not known.
add_test(NAME report_json_odd_job
         COMMAND sh -c "\"$1\" --json odd_job.json \"$2/odd-job\" \
           >/dev/null 2>&1 \
           && diff -u \"$2/odd-job.expected.json\" odd_job.json"
                 sh ${report} ${data})
add_test(NAME report_json_unwritable
         COMMAND sh -c "! \"$1\" --json no-such-dir/job.json \"$2/job\" \
           >/dev/null 2>json.err && grep -q 'cannot write' json.err"
                 sh ${report} ${data})
add_test(NAME report_version
         COMMAND sh -c "\"$1\" --version | grep -q '^heapline-report [0-9]'"
                 sh ${report})
add_test(NAME report_usage
         COMMAND sh -c "! \"$1\" 2>usage.err && grep -q '^usage:' usage.err"
                 sh ${report})

# A clean job warns about nothing.
add_test(NAME report_clean_job
         COMMAND sh -c "\"$1\" \"$2/job\" >/dev/null 2>clean.err \
           && test ! -s clean.err"
                 sh ${report} ${data})
# Two records with the same rank hint at a stale file left in the directory.
add_test(NAME report_duplicate_rank
         COMMAND sh -c "\"$1\" \"$2/duplicate-rank\" >/dev/null \
           2>duplicate_rank.err && grep -q \
           'duplicate rank 1 in .*heapline.a.csv and .*heapline.b.csv' \
           duplicate_rank.err"
                 sh ${report} ${data})
# A snapshot left by a killed process is reported as such.
add_test(NAME report_snapshot
         COMMAND sh -c "\"$1\" \"$2/snapshot\" >/dev/null 2>snapshot.err \
           && grep -q 'no exit record for rank 1 (killed?)' snapshot.err"
                 sh ${report} ${data})
add_test(NAME report_several_jobs
         COMMAND sh -c "\"$1\" \"$2/several-jobs\" >/dev/null \
           2>several_jobs.err && grep -q \
           'records from several jobs: 4242, 5151' several_jobs.err"
                 sh ${report} ${data})
# A huge rank must neither take long nor fill the memory.
add_test(NAME report_huge_rank
         COMMAND sh -c "\"$1\" \"$2/huge-rank\" >/dev/null 2>huge_rank.err \
           && grep -q 'missing ranks: 1, 2, 3, .*19, 20, [.][.][.] ' \
           huge_rank.err"
                 sh ${report} ${data})
set_tests_properties(report_huge_rank PROPERTIES TIMEOUT 10)
