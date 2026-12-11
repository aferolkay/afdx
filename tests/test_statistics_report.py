#!/usr/bin/env python3
"""Focused file-format and terminal tests for the statistics report.

These fixtures are deliberately small: they distinguish absent measurements
from zero, and pooled observations from their overlapping detailed series.
No OMNeT++ installation or simulation executable is needed.
"""
from pathlib import Path
import subprocess
import sys
import tempfile
import textwrap
import unittest


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from statistics_report import load_results


class TemporaryResultFiles(unittest.TestCase):
    def setUp(self):
        self.temporary_directory = tempfile.TemporaryDirectory()
        self.directory = Path(self.temporary_directory.name)
        self.addCleanup(self.temporary_directory.cleanup)

    def write(self, name, content):
        path = self.directory / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(textwrap.dedent(content).lstrip(), encoding="utf-8")
        return path

    def one_run(self):
        runs = load_results(self.directory)
        self.assertEqual(len(runs), 1)
        return runs[0]


class ResultFilesTest(TemporaryResultFiles):
    def test_scalar_only_distinguishes_zero_from_absence(self):
        self.write("run.sca", """
            version 3
            run example
            scalar AutoNetwork.statistics sourceCreationTime[vl=0x1000]:count 3
            scalar AutoNetwork.statistics queueDrops[vl=0x1000]:count 0
        """)

        run = self.one_run()
        self.assertEqual(run.run_id, "example")
        self.assertEqual(run.get("sourceCreationTime", vl="0x1000").value("count"), 3)
        self.assertEqual(run.get("queueDrops", vl="0x1000").value("count"), 0)
        self.assertIsNone(run.get("policingDrops", vl="0x1000"))
        self.assertIsNone(run.get("queueDrops", vl="0x1000").value("mean"))

    def test_stats_fields_and_attributes_are_read_independently(self):
        self.write("run.sca", """
            version 3
            run example
            attr configname "Example configuration"
            statistic AutoNetwork.statistics bagWaitTime[vl=0x1000]:stats
            field count 3
            field mean 0.003
            field min 0.002
            field max 0.004
            attr metric bagWaitTime
            attr unit s
            statistic AutoNetwork.ESGroup[0].messageSink lifeTime:stats
            field count 99
            field mean 100
        """)

        measurement = self.one_run().get("bagWaitTime", vl="0x1000")
        self.assertEqual(measurement.value("count"), 3)
        self.assertAlmostEqual(measurement.value("mean"), 0.003)
        self.assertAlmostEqual(measurement.value("min"), 0.002)
        self.assertAlmostEqual(measurement.value("max"), 0.004)

    def test_vectors_supply_missing_summaries(self):
        self.write("run.vec", """
            version 3
            run example
            vector 0 AutoNetwork.statistics bagWaitTime[vl=0x1000]:vector ETV
            attr unit s
            0 10 0.010 0.002
            0 11 0.014 0.004
            0 12 0.018 0.003
        """)

        measurement = self.one_run().get("bagWaitTime", vl="0x1000")
        self.assertEqual(measurement.value("count"), 3)
        self.assertAlmostEqual(measurement.value("mean"), 0.003)
        self.assertAlmostEqual(measurement.value("min"), 0.002)
        self.assertAlmostEqual(measurement.value("max"), 0.004)
        self.assertIsNone(measurement.value("timeavg"))

    def test_empty_registered_vector_has_zero_count_and_no_extrema(self):
        self.write("run.vec", """
            run example
            vector 0 AutoNetwork.statistics queueDrops[vl=0x1000]:vector ETV
        """)

        measurement = self.one_run().get("queueDrops", vl="0x1000")
        self.assertEqual(measurement.value("count"), 0)
        self.assertIsNone(measurement.value("mean"))
        self.assertIsNone(measurement.value("min"))
        self.assertIsNone(measurement.value("max"))

    def test_scalar_summaries_take_precedence_over_vector_fallbacks(self):
        # Different counts can occur when vector recording intervals are used.
        self.write("run.sca", """
            run example
            statistic AutoNetwork.statistics bagWaitTime[vl=0x1000]:stats
            field count 10
            field mean 0.005
            field max 0.009
        """)
        self.write("run.vec", """
            run example
            vector 0 AutoNetwork.statistics bagWaitTime[vl=0x1000]:vector ETV
            0 10 0.010 0.002
            0 11 0.014 0.004
        """)

        measurement = self.one_run().get("bagWaitTime", vl="0x1000")
        self.assertEqual(measurement.value("count"), 10)
        self.assertAlmostEqual(measurement.value("mean"), 0.005)
        self.assertAlmostEqual(measurement.value("max"), 0.009)
        self.assertAlmostEqual(measurement.value("min"), 0.002)

    def test_partial_vector_count_difference_is_reported(self):
        self.write("run.sca", """
            run example
            scalar AutoNetwork.statistics sourceCreationTime[vl=0x1000]:count 10
        """)
        self.write("run.vec", """
            run example
            vector 0 AutoNetwork.statistics sourceCreationTime[vl=0x1000]:vector ETV
            0 1 0.001 0.001
        """)

        run = self.one_run()
        self.assertEqual(run.get("sourceCreationTime", vl="0x1000").value("count"), 10)
        self.assertTrue(run.warnings)

    def test_occupancy_uses_recorded_time_average(self):
        self.write("run.sca", """
            run example
            scalar AutoNetwork.statistics queueLengthBits[switch=0,port=2]:timeavg 190
            scalar AutoNetwork.statistics queueLengthBits[switch=0,port=2]:max 1000
        """)
        self.write("run.vec", """
            run example
            vector 0 AutoNetwork.statistics queueLengthBits[switch=0,port=2]:vector ETV
            0 1 0 100
            0 2 0.009 1000
        """)

        measurement = self.one_run().get("queueLengthBits", switch="0", port="2")
        self.assertEqual(measurement.value("timeavg"), 190)
        self.assertEqual(measurement.value("min"), 100)
        self.assertEqual(measurement.value("max"), 1000)
        self.assertEqual(measurement.value("mean"), 550)

    def test_vector_only_occupancy_does_not_guess_final_simulation_time(self):
        self.write("run.vec", """
            run example
            vector 0 AutoNetwork.statistics queueLengthBits[switch=0,port=2]:vector ETV
            0 1 0 0
            0 2 0.009 1000
        """)

        measurement = self.one_run().get("queueLengthBits", switch="0", port="2")
        self.assertEqual(measurement.value("min"), 0)
        self.assertIsNone(measurement.value("timeavg"))

    def test_pooled_and_receiver_measurements_remain_independent(self):
        self.write("run.sca", """
            run example
            scalar AutoNetwork.statistics sourceCreationTime[vl=0x1000]:count 2
            statistic AutoNetwork.statistics endToEndLatency[vl=0x1000]:stats
            field count 4
            field mean 0.003
            statistic AutoNetwork.statistics endToEndLatency[vl=0x1000,receiver=19]:stats
            field count 2
            field mean 0.002
            statistic AutoNetwork.statistics endToEndLatency[vl=0x1000,receiver=20]:stats
            field count 2
            field mean 0.004
        """)

        run = self.one_run()
        self.assertEqual(run.get("sourceCreationTime", vl="0x1000").value("count"), 2)
        self.assertEqual(run.get("endToEndLatency", vl="0x1000").value("count"), 4)
        self.assertEqual(run.get("endToEndLatency", vl="0x1000", receiver="19").value("count"), 2)
        self.assertAlmostEqual(run.get("endToEndLatency", vl="0x1000", receiver="20").value("mean"), 0.004)

    def test_dimension_order_does_not_create_separate_measurements(self):
        self.write("run.sca", """
            run example
            scalar AutoNetwork.statistics tokenCredit[switch=0,vl=0x1000]:min 50
        """)
        self.write("run.vec", """
            run example
            vector 0 AutoNetwork.statistics tokenCredit[vl=0x1000,switch=0]:vector ETV
            0 1 0.001 60
            0 2 0.002 80
        """)

        measurement = self.one_run().get("tokenCredit", vl="0x1000", switch="0")
        self.assertEqual(measurement.value("min"), 50)
        self.assertEqual(measurement.value("max"), 80)
        self.assertEqual(measurement.value("count"), 2)

    def test_run_sections_reset_vector_ids_and_join_matching_scalar_runs(self):
        self.write("runs.vec", """
            run first
            vector 0 AutoNetwork.statistics bagWaitTime[vl=0x1000]:vector ETV
            0 1 0.001 0.002
            run second
            vector 0 AutoNetwork.statistics bagWaitTime[vl=0x1000]:vector ETV
            0 1 0.001 0.004
        """)
        self.write("runs.sca", """
            run second
            scalar AutoNetwork.statistics sourceCreationTime[vl=0x1000]:count 20
            run first
            scalar AutoNetwork.statistics sourceCreationTime[vl=0x1000]:count 10
        """)

        runs = {run.run_id: run for run in load_results(self.directory)}
        self.assertEqual(set(runs), {"first", "second"})
        self.assertEqual(runs["first"].get("sourceCreationTime", vl="0x1000").value("count"), 10)
        self.assertAlmostEqual(runs["first"].get("bagWaitTime", vl="0x1000").value("mean"), 0.002)
        self.assertEqual(runs["second"].get("sourceCreationTime", vl="0x1000").value("count"), 20)
        self.assertAlmostEqual(runs["second"].get("bagWaitTime", vl="0x1000").value("mean"), 0.004)

    def test_duplicate_scalar_measurement_across_files_is_an_error(self):
        content = """
            run example
            scalar AutoNetwork.statistics queueDrops[vl=0x1000]:count 0
        """
        self.write("original.sca", content)
        self.write("copied.sca", content)
        with self.assertRaises(ValueError):
            load_results(self.directory)

    def test_duplicate_vector_measurement_across_files_is_an_error(self):
        content = """
            run example
            vector 0 AutoNetwork.statistics bagWaitTime[vl=0x1000]:vector ETV
            0 1 0.001 0.002
        """
        self.write("original.vec", content)
        self.write("copied.vec", content)
        with self.assertRaises(ValueError):
            load_results(self.directory)

    def test_malformed_selected_vector_row_is_an_error(self):
        self.write("broken.vec", """
            run example
            vector 0 AutoNetwork.statistics bagWaitTime[vl=0x1000]:vector ETV
            0 1 0.001 not-a-number
        """)
        with self.assertRaises(ValueError):
            load_results(self.directory)

    def test_malformed_selected_scalar_is_an_error(self):
        self.write("broken.sca", """
            run example
            scalar AutoNetwork.statistics queueDrops[vl=0x1000]:count invalid
        """)
        with self.assertRaises(ValueError):
            load_results(self.directory)

    def test_missing_run_is_an_error(self):
        self.write("broken.sca", """
            version 3
            scalar AutoNetwork.statistics queueDrops[vl=0x1000]:count 0
        """)
        with self.assertRaises(ValueError):
            load_results(self.directory)

    def test_noncollector_statistics_are_not_custom_results(self):
        self.write("unrelated.sca", """
            run example
            scalar AutoNetwork.ESGroup[0].messageSource[0] created:last 50
        """)
        with self.assertRaises(ValueError):
            load_results(self.directory)

    def test_index_alone_contains_no_measurements(self):
        self.write("run.vci", "version 3\n")
        with self.assertRaises(ValueError):
            load_results(self.directory)

    def test_recursive_search_is_explicit(self):
        self.write("nested/run.sca", """
            run example
            scalar AutoNetwork.statistics sourceCreationTime[vl=0x1000]:count 2
        """)
        with self.assertRaises(ValueError):
            load_results(self.directory)
        runs = load_results(self.directory, recursive=True)
        self.assertEqual(len(runs), 1)
        self.assertEqual(runs[0].run_id, "example")


class TerminalReportTest(TemporaryResultFiles):
    def setUp(self):
        super().setUp()
        self.write("example.sca", """
            version 3
            run terminal-example
            scalar AutoNetwork.statistics sourceCreationTime[vl=0x1000]:count 3
            scalar AutoNetwork.statistics queueDrops[vl=0x1000]:count 0
            scalar AutoNetwork.statistics sourceCreationTime[vl=0x2000]:count 5
            statistic AutoNetwork.statistics endToEndLatency[vl=0x1000,receiver=19]:stats
            field count 3
            field min 0.001
            field mean 0.002
            field max 0.003
            scalar AutoNetwork.statistics queueLengthBits[switch=0,port=2]:timeavg 190
            scalar AutoNetwork.statistics queueLengthBits[switch=0,port=2]:max 1000
        """)

    def command(self, *arguments):
        return subprocess.run(
            [sys.executable, str(ROOT / "scripts" / "report_statistics.py"),
             str(self.directory), *arguments],
            text=True, capture_output=True, check=False,
        )

    def test_redirected_terminal_output_uses_no_color(self):
        result = self.command()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("terminal-example", result.stdout)
        self.assertIn("0x1000", result.stdout)
        self.assertIn("0x2000", result.stdout)
        self.assertNotIn("\x1b[", result.stdout)

    def test_vl_filter_selects_requested_vl(self):
        result = self.command("--vl", "0x1000", "--color", "never")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("0x1000", result.stdout)
        self.assertNotIn("0x2000", result.stdout)

    def test_forced_color_is_available_when_redirected(self):
        result = self.command("--color", "always")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("\x1b[", result.stdout)


if __name__ == "__main__":
    unittest.main()
