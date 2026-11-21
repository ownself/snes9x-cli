import argparse
from pathlib import Path
from tempfile import TemporaryDirectory
import wave

from agent_client import AgentClient


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--rom', type=Path, required=True)
    parser.add_argument('--exe', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=args.output.resolve()) as scratch:
        work = Path(scratch)
        with (work / 'core.log').open('w', encoding='utf-8') as log:
            client = AgentClient(args.exe.resolve(), log)
            try:
                assert client.call('capabilities')['audio_capture'] is True
                wav = str(work / 'capture.wav')
                state = str(work / 'baseline.cbor')
                assert client.request('audio.capture', frames=180, path=wav)['error']['code'] == 'NO_ROM'
                client.call('rom.load', path=str(args.rom.resolve()))
                client.call('emulation.step', frames=600)
                client.call('state.save', path=state)
                assert client.request('audio.capture', frames=0, path=wav)['error']['code'] == 'OUT_OF_RANGE'
                assert client.request('audio.capture', frames=3601, path=wav)['error']['code'] == 'OUT_OF_RANGE'
                result = client.call('audio.capture', frames=180, path=wav)
                assert result['frame'] == 780 and result['frames_executed'] == 180
                assert client.request('audio.capture', frames=180, path=wav)['error']['code'] == 'FILE_EXISTS'
                assert client.call('status')['frame'] == 780
                with wave.open(wav, 'rb') as stream:
                    assert stream.getsampwidth() == 2 and stream.getnchannels() == result['channels'] == 2
                    assert stream.getframerate() == result['sample_rate']
                    assert stream.getnframes() == result['sample_frames'] > 0
                captured = client.call('memory.read', space='wram', offset=0, length=4096)
                client.call('state.load', path=state)
                client.call('emulation.step', frames=180)
                assert client.call('status')['frame'] == result['frame']
                assert client.call('memory.read', space='wram', offset=0, length=4096) == captured
                print(f"PASS: {result['sample_frames']} stereo sample frames at {result['sample_rate']} Hz; frame and WRAM match normal step")
            finally:
                client.close()


if __name__ == '__main__':
    main()
