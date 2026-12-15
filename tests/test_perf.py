import unittest
from performance import ClusterPolicy


class PerformanceTests(unittest.TestCase):
    def test_find_big_cores(self):
        capacities = {i: 435 if i < 6 else 1024 for i in range(8)}
        self.assertEqual(ClusterPolicy.select(capacities), {6, 7})

    def test_flat_or_too_small(self):
        for sizes in ({}, {1: 500, 2: 500, 3: 500, 4: 500}, {1: 300, 2: 1000}):
            self.assertEqual(ClusterPolicy.select(sizes), set())
