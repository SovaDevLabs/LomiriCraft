"""Schedule individual game threads, without changing global CPU/GPU policy."""

from pathlib import Path
import os


class ClusterPolicy:
    def __init__(self, pid):
        self.pid = pid
        self.applied = {}
        self.cores = set()
        self.fast = set()
        try:
            self.cores = os.sched_getaffinity(pid)
            sizes = {
                i: int(Path(f"/sys/devices/system/cpu/cpu{i}/cpu_capacity").read_text())
                for i in self.cores
            }
            self.fast = self.select(sizes)
        except (AttributeError, OSError, ValueError):
            pass

    @staticmethod
    def select(sizes):
        if not sizes:
            return set()
        best = max(sizes.values())
        fast = {i for i, v in sizes.items() if v >= best * 0.85}
        if (
            len(fast) < 2
            or len(sizes) - len(fast) < 2
            or min(sizes.values()) > best * 0.75
        ):
            return set()
        return fast

    def update(self):
        if not self.fast:
            return
        try:
            tasks = list(Path(f"/proc/{self.pid}/task").iterdir())
        except OSError:
            return
        for task in tasks:
            try:
                tid = int(task.name)
                name = (task / "comm").read_text().strip()
                if self.applied.get(tid) == name:
                    continue
                if name in ("Render thread", "Server thread"):
                    mask = self.fast
                elif name.startswith(
                    (
                        "C1 Compiler",
                        "C2 Compiler",
                        "Worker-Main-",
                        "IO-Worker-",
                        "G1 Conc",
                        "G1 Refine",
                    )
                ):
                    mask = self.cores - self.fast
                else:
                    # Child threads inherit the creator's affinity on Linux.
                    mask = self.cores
                if os.sched_getaffinity(tid) != mask:
                    os.sched_setaffinity(tid, mask)
                self.applied[tid] = name
            except (OSError, ValueError):
                continue
