"""Causal clip model and one-frame model built from the same Keras layers."""
import math
import tensorflow as tf


class CausalKWS:
    def __init__(self, config):
        self.config = config
        filters = config['model']['block_filters']
        dilations = config['model']['dilations']
        stem = config['model']['stem_filters']
        self.stem = tf.keras.layers.Conv2D(stem, (3, 3), strides=(1, 2), padding='valid', use_bias=False, name='stem')
        self.stem_bn = tf.keras.layers.BatchNormalization(name='stem_bn')
        self.blocks = []
        self.stream_depths = []
        for i, (channels, dilation) in enumerate(zip(filters, dilations)):
            depth = tf.keras.layers.DepthwiseConv2D((3, 1), dilation_rate=(dilation, 1),
                                                     padding='valid', use_bias=False, name=f'dw_{i}')
            self.stream_depths.append(tf.keras.layers.DepthwiseConv2D((3,1),padding='valid',
                                                                       use_bias=False,name=f'dw_stream_{i}'))
            point = tf.keras.layers.Conv2D(channels, 1, use_bias=False, name=f'pw_{i}')
            bn = tf.keras.layers.BatchNormalization(name=f'bn_{i}')
            self.blocks.append((dilation, depth, point, bn))
        self.head = tf.keras.layers.Dense(1, activation='sigmoid', name='probability')
        self.last_frame = tf.keras.layers.Cropping2D(cropping=((config['frames_per_clip']-1, 0), (0, 0)), name='last_frame')
        self.freq_pool = tf.keras.layers.GlobalAveragePooling2D(name='frequency_mean')
        self.width = (config['audio']['mel_bins'] - 3) // 2 + 1

    def _stem(self, x):
        return tf.nn.relu(self.stem_bn(self.stem(x)))

    @staticmethod
    def _block(x, depth, point, bn):
        return tf.nn.relu(bn(point(depth(x))))

    def clip_model(self):
        t = self.config['frames_per_clip']
        m = self.config['audio']['mel_bins']
        inp = tf.keras.Input((t, m, 1), name='features')
        x = tf.keras.layers.ZeroPadding2D(padding=((2,0),(0,0)), name='stem_left_pad')(inp)
        x = self._stem(x)
        for d, depth, point, bn in self.blocks:
            x = self._block(tf.keras.layers.ZeroPadding2D(padding=((2*d,0),(0,0)), name=f'left_pad_{d}')(x), depth, point, bn)
        x = self.freq_pool(self.last_frame(x))
        return tf.keras.Model(inp, self.head(x), name='vika_clip')

    def stream_model(self):
        m = self.config['audio']['mel_bins']
        frame = tf.keras.Input((1, m, 1), name='frame')
        states = [tf.keras.Input((2, m, 1), name='state_stem')]
        x = tf.concat([states[0], frame], axis=1)
        next_states = [x[:, 1:, :, :]]
        x = self._stem(x)
        channels = self.config['model']['stem_filters']
        for i, (d, depth, point, bn) in enumerate(self.blocks):
            state = tf.keras.Input((2*d, self.width, channels), name=f'state_{i}')
            states.append(state)
            stacked = tf.concat([state, x], axis=1)
            next_states.append(stacked[:, 1:, :, :])
            spaced = tf.concat([stacked[:,0:1,:,:], stacked[:,d:d+1,:,:],
                                stacked[:,2*d:2*d+1,:,:]], axis=1)
            x = self._block(spaced, self.stream_depths[i], point, bn)
            channels = self.config['model']['block_filters'][i]
        x = tf.reduce_mean(x, axis=2)
        x = tf.reshape(x, [-1, channels])
        return tf.keras.Model([frame] + states, [self.head(x)] + next_states, name='vika_stream')

    def sync_stream_depth_weights(self):
        for (_, depth, _, _), stream_depth in zip(self.blocks, self.stream_depths):
            stream_depth.set_weights(depth.get_weights())

    def zero_states(self, batch=1):
        m = self.config['audio']['mel_bins']
        result = [tf.zeros((batch, 2, m, 1), tf.float32)]
        channels = self.config['model']['stem_filters']
        for i, d in enumerate(self.config['model']['dilations']):
            result.append(tf.zeros((batch, 2*d, self.width, channels), tf.float32))
            channels = self.config['model']['block_filters'][i]
        return result


def architecture_report(config, clip):
    channels = config['model']['stem_filters']
    width = (config['audio']['mel_bins'] - 3) // 2 + 1
    macs_frame = 3*3*width*channels
    for out in config['model']['block_filters']:
        macs_frame += width * (3*channels + channels*out)
        channels = out
    macs_frame += channels
    receptive_frames = 3 + 2 * sum(config['model']['dilations'])
    return {'parameters': clip.count_params(), 'macs_per_frame_estimate': macs_frame,
            'macs_per_clip_estimate': macs_frame*config['frames_per_clip'],
            'receptive_frames': receptive_frames,
            'receptive_field_ms': int((receptive_frames - 1)*config['audio']['hop_samples']/16 +
                                      config['audio']['frame_samples']/16)}
