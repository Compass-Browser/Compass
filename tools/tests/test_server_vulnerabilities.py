# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.

import json
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

import server_vulnerabilities as checks  # noqa: E402

START = [{'config': {'protocol_version': 'v1.0.0'}},
         {'progress': {'message': 'Scanning'}}]


def output(*found):
  """As govulncheck writes it: indented objects one after another."""
  return '\n'.join(json.dumps(m, indent=2) for m in [*START, *found])


def finding(name, **frame):
  return {'finding': {'osv': name, 'trace': [{'module': 'm', **frame}]}}


class ReachedTest(unittest.TestCase):

  def test_only_what_is_called(self):
    text = output({'osv': {'id': 'GO-1', 'summary': 'One'}},
                  {'osv': {'id': 'GO-2', 'summary': 'Two'}},
                  finding('GO-1'), finding('GO-1', function='Read'),
                  finding('GO-2'), finding('GO-2', package='p'))
    self.assertEqual(checks.reached(text), {'GO-1': 'One'})

  def test_nothing(self):
    self.assertEqual(checks.reached(output()), {})

  def test_no_answer_is_not_none(self):
    for text in ('', '\n', '{"config": {}}', output() + '\n{"finding": {'):
      with self.assertRaises(checks.CannotRun):
        checks.reached(text)


if __name__ == '__main__':
  unittest.main()
