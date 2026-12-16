# SPDX-License-Identifier: Apache-2.0
import unittest
from tools.export_rounds import collect


def fetch(device, offset):
    return {
        "newest": 12,
        "per_turn": 840,
        "boot": "12345678910000000123",
        "errors": 0,
        "row": {
            "seq": 12 - offset,
            "boot": "111" if offset else "12345678910000000123",
            "slot": offset % 2,
            "result": "pending" if offset == 1 else "returned",
            "free_counts": 17170,
            "powered_counts": 2520,
        },
    }


class ExportTest(unittest.TestCase):
    def test_reset_and_distances(self):
        _, rows = collect("device", fetch)
        self.assertEqual([r["seq"] for r in rows], list(range(5, 13)))
        self.assertEqual(rows[-2]["result"], "incomplete")
        self.assertEqual(rows[-2]["slot"], "right")
        self.assertFalse(rows[-1]["prior_boot"])
        self.assertEqual(rows[-1]["turns_unpowered"], 20.4405)
        self.assertEqual(rows[-1]["turns_total"], 23.4405)

    def test_changed_boot(self):
        def different(device, offset):
            data = fetch(device, offset)
            if offset == 3:
                data["boot"] = "new"
            return data

        with self.assertRaises(RuntimeError):
            collect("device", different)

    def test_empty(self):
        _, rows = collect("device", lambda *_: {"newest": 0})
        self.assertEqual(rows, [])


if __name__ == "__main__":
    unittest.main()
