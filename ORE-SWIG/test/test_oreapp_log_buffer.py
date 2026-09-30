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


class OREAppLogBufferTest(unittest.TestCase):
    """Test the public OREApp logging interfaces."""

    def test_file_backed_run_exposes_logs_in_buffer_and_file(self) -> None:
        """A file-backed run exposes identical FIFO messages in Python."""
        with tempfile.TemporaryDirectory() as temp_dir:
            run_dir = Path(temp_dir)
            shutil.copytree(EXAMPLE_INPUT, run_dir / "Input")
            previous_dir = Path.cwd()

            try:
                os.chdir(run_dir)
                params = ORE.Parameters()
                params.fromFile("Input/ore.xml")
                app = ORE.OREApp(params)
                try:
                    app.run()

                    logger = app.getLogger("BufferLogger")
                    buffered_messages = []
                    while logger.hasNext():
                        buffered_messages.append(logger.next())

                    log_file = run_dir / "Output" / "log.txt"
                    file_messages = log_file.read_text(
                        encoding="utf-8"
                    ).splitlines()

                    self.assertTrue(buffered_messages)
                    self.assertEqual(buffered_messages, file_messages)
                    self.assertTrue(
                        any(
                            "initFromParameters done" in message
                            for message in buffered_messages
                        )
                    )
                    self.assertTrue(
                        any(
                            "ORE done." in message
                            for message in buffered_messages
                        )
                    )
                    self.assertFalse(
                        any(
                            message.startswith(("DEBUG", "DATA"))
                            for message in buffered_messages
                        )
                    )
                finally:
                    app.closeLog()
            finally:
                os.chdir(previous_dir)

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


if __name__ == "__main__":
    unittest.main()
