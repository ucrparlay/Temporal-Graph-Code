# Temporal Graph Code

## Building

```sh
git submodule update --init --recursive
mkdir build
cd build
cmake ..
make -j
```

## Run Tests

```sh
(cd build && cmake .. && make all -j $(nproc) && ./tests/run_tests)
```
