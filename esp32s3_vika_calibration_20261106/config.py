from pathlib import Path
import yaml


def load_config(path='configs/wakeword.yaml'):
    with Path(path).open(encoding='utf-8') as stream:
        config = yaml.safe_load(stream)
    audio = config['audio']
    assert audio['sample_rate'] == 16000 and audio['window_samples'] == 24000
    assert audio['frame_samples'] == 480 and audio['fft_size'] == 512
    assert audio['window_samples'] % audio['hop_samples'] == 0
    config['frames_per_clip'] = audio['window_samples'] // audio['hop_samples']
    return config
