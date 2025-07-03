
import subprocess


def run_bfs(n, m):
    subprocess.run(["./build/benchmark/bfs", "-n", str(n), "-m", str(m)])


if __name__ == "__main__":
    for n in [1000, 10000, 100000, 1000000]:
        for m in [1000, 10000, 100000, 1000000]:
            run_bfs(n, m)
