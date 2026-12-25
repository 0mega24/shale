#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""A monitor refuses each frame, and each frame has new damage: shale still answers, waits longer between
the tries, and draws again when the monitor takes a frame. One refused frame is no error: a GPU can be busy. query
--perf counts them, and the ones that came a refresh late."""
import os
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Session  # noqa: E402

refused = Path(os.environ['TMPDIR'], 'refused')
refused.write_text('')
with Session(WLR_HEADLESS_OUTPUTS='1', FAIL_COMMIT=str(refused), LD_PRELOAD=os.environ['FAIL_COMMIT_SO']) as session:
    client = session.client()
    client('open', 'a')
    session.ipc('monitor', 'HEADLESS-1', '--mode', '1280x720@10')  # slow, so that a second try is in time on a busy machine

    def counts():
        monitor = session.query('--perf')['monitors']['HEADLESS-1']
        return monitor['commits_refused'], monitor['refreshes_missed']
    assert counts() == (0, 0), counts()
    refused.write_text('HEADLESS-1 once')
    client('draw', 'a')
    session.wait(lambda: client.take('frame a'), 'the frame after a refused one')
    log = session.tail()
    assert 'recovered after 1 failure' in log and 'commit failed' not in log, log
    assert 'the kernel is busy' not in log, log
    refused.write_text('HEADLESS-1 busy')
    client('draw', 'a')
    session.wait(lambda: client.take('frame a'), 'the frame after a busy kernel')
    line, = [line for line in session.tail().splitlines() if 'the kernel is busy' in line]
    assert re.search(r'HEADLESS-1: .* a commit: buffer, state 0x\w+, pointer plane off, last flip \d+\.\d+ ms ago', line), line
    assert float(line.split('last flip ')[1].split()[0]) < 60000, line
    assert counts() == (2, 0), counts()
    session.ipc('monitor', 'HEADLESS-1', '--mode', '1280x720@60')
    refused.write_text('HEADLESS-1')
    client('draw', 'a')

    def failures():
        """The last number of failed commits in the log, which has the powers of two."""
        lines = [line for line in session.tail().splitlines() if 'commit failed' in line]
        return int(lines[-1].split('commit failed ')[1].split()[0]) if lines else 0
    while failures() < 4:  # shale answers between them
        session.state().listed()
    assert 'frame a' not in client.events, 'a frame came through'
    refused.write_text('')
    session.wait(lambda: client.take('frame a'), 'a frame after the monitor works again')
    assert failures() <= 64, f'{failures()} tries'
    tries, missed = counts()
    assert tries >= 6 and missed == 1, (tries, missed)
