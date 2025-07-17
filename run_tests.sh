(cd build && cmake .. && make all -j $(nproc) && ./tests/run_tests)
