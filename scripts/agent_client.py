"""Synchronous JSONL subprocess client (Python 3.9+). No ROM data bundled."""
import json
import subprocess


class AgentClient:
    def __init__(self, executable, log):
        self.process = subprocess.Popen(
            [str(executable)], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            stderr=log, text=True, encoding='utf-8', bufsize=1)
        self.sequence = 0

    def request(self, command, **arguments):
        self.sequence += 1
        request = dict(id=self.sequence, command=command, **arguments)
        self.process.stdin.write(json.dumps(request, ensure_ascii=False) + '\n')
        self.process.stdin.flush()
        line = self.process.stdout.readline()
        if not line:
            raise RuntimeError(f'CLI terminated: {self.process.poll()}')
        result = json.loads(line)
        if result['id'] != self.sequence:
            raise RuntimeError('Response ID mismatch')
        return result

    def call(self, command, **arguments):
        response = self.request(command, **arguments)
        if not response['ok']:
            raise RuntimeError(response['error'])
        return response['result']

    def close(self):
        if self.process.poll() is None:
            self.call('quit')
        code = self.process.wait(timeout=10)
        if code:
            raise RuntimeError(f'CLI exited with {code}')
