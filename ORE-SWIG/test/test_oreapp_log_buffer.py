"""Integration tests for retrieving OREApp logs through Python."""

import os
import shutil
import tempfile
import unittest
from pathlib import Path

import ORE


EXAMPLE_INPUT = (
    Path(__file__).resolve().parents[2]
    / "Examples"
    / "ORE-Python"
    / "Notebooks"
    / "Example_1"
    / "Input"
)

# OREApp destruction clears the process-wide logger registry.

class OREAppLogBufferTest(unittest.TestCase):
    """Test the public OREApp logging interfaces."""

    def test_file_backed_run_does_not_buffer_logs_by_default(self) -> None:
        """A run using Parameters writes logs to file without buffering."""
        with tempfile.TemporaryDirectory() as temp_dir:
            run_dir = Path(temp_dir)
            shutil.copytree(EXAMPLE_INPUT, run_dir / "Input")
            previous_dir = Path.cwd()
            app = None

            try:
                os.chdir(run_dir)
                params = ORE.Parameters()
                params.fromFile("Input/ore.xml")
                app = ORE.OREApp(params)
                app.run()

                with self.assertRaises(RuntimeError):
                    app.getLogger("BufferLogger")

                log_file = run_dir / "Output" / "log.txt"
                file_messages = log_file.read_text(
                    encoding="utf-8"
                ).splitlines()

                self.assertTrue(file_messages)
                self.assertTrue(
                    any(
                        "initFromParameters done" in message
                        for message in file_messages
                    )
                )
                self.assertTrue(
                    any(
                        "ORE done." in message
                        for message in file_messages
                    )
                )
                self.assertFalse(
                    any(
                        message.startswith(("DEBUG", "DATA"))
                        for message in file_messages
                    )
                )
            finally:
                if app is not None:
                    app.closeLog()
                    app = None
                os.chdir(previous_dir)

    def test_file_backed_logging_is_disabled_by_default(self) -> None:
        """File logging is not buffered without opt-in."""
        with tempfile.TemporaryDirectory() as temp_dir:
            log = ORE.Log.instance()
            previous_mask = log.mask()
            input_log = Path(temp_dir) / "input-parameters.log"
            apps = [
                (
                    ORE.OREApp(ORE.Parameters()),
                    "",
                ),
                (
                    ORE.OREApp(
                        ORE.InputParameters(),
                        str(input_log),
                        255,
                        False,
                        True,
                    ),
                    input_log,
                ),
            ]

            try:
                for app, log_file in apps:
                    try:
                        app.setupLog(255, temp_dir, str(log_file))
                        with self.assertRaises(RuntimeError):
                            app.getLogger("BufferLogger")
                    finally:
                        app.closeLog()
            finally:
                log.setMask(previous_mask)
                apps.clear()
                app = None

    def test_input_parameters_constructor_can_buffer_file_logs(self) -> None:
        """InputParameters construction can opt in to file log buffering."""
        with tempfile.TemporaryDirectory() as temp_dir:
            log = ORE.Log.instance()
            previous_mask = log.mask()
            log_file = Path(temp_dir) / "log.txt"
            app = ORE.OREApp(
                ORE.InputParameters(),
                str(log_file),
                255,
                False,
                True,
                True,
            )

            try:
                app.setupLog(255, temp_dir, str(log_file))
                ORE.WLOG("input parameters constructor message")

                logger = app.getLogger("BufferLogger")
                buffered_messages = [logger.next()]
                file_messages = log_file.read_text(
                    encoding="utf-8"
                ).splitlines()

                self.assertEqual(buffered_messages, file_messages)
            finally:
                app.closeLog()
                log.setMask(previous_mask)
                app = None

    def test_input_parameters_constructor_buffers_when_log_file_is_empty(
        self,
    ) -> None:
        """An empty log file keeps buffer logging active."""
        with tempfile.TemporaryDirectory() as temp_dir:
            log = ORE.Log.instance()
            previous_mask = log.mask()
            app = ORE.OREApp(ORE.InputParameters())

            try:
                app.setupLog(255, temp_dir, "")
                ORE.WLOG("buffer-only input parameters message")

                logger = app.getLogger("BufferLogger")
                self.assertIn(
                    "buffer-only input parameters message",
                    logger.next(),
                )
                self.assertFalse(logger.hasNext())
            finally:
                app.closeLog()
                log.setMask(previous_mask)
                app = None

    def test_no_file_setup_keeps_filtered_fifo_buffer(self) -> None:
        """No-file logging keeps the existing mask and FIFO contract."""
        app = ORE.OREApp(ORE.Parameters())
        log = ORE.Log.instance()
        previous_mask = log.mask()

        try:
            app.setupLog(ORE.ORE_NOTICE)
            log.setMask(255)
            ORE.WLOG("first buffered message")
            ORE.LOG("second buffered message")
            ORE.DLOG("filtered debug message")

            logger = app.getLogger("BufferLogger")
            messages = [logger.next(), logger.next()]

            self.assertIn("first buffered message", messages[0])
            self.assertIn("second buffered message", messages[1])
            self.assertFalse(logger.hasNext())
        finally:
            app.closeLog()
            log.setMask(previous_mask)
            app = None


if __name__ == "__main__":
    unittest.main()
