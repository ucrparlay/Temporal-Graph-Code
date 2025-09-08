# Temporal Graph Code

## Pre-commit install

```sh
pip install pre-commit
pre-commit install
pre-commit
```

## Building

```sh
git submodule update --init --recursive
mkdir build
cd build
cmake ..
make
```

## Run Tests

```sh
(cd build && cmake .. && make all -j $(nproc) && ./tests/run_tests)
```
