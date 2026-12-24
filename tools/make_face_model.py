#!/usr/bin/env python3
"""Builds src/resources/face/face.sgm, the offline face model of the sign-in screen, from two public models:

  face_detection_yunet_2023mar.onnx     YuNet, finds faces and 5 landmarks   (MIT, Shiqi Yu)
  face_recognition_sface_2021dec.onnx   SFace, 128 numbers that describe a face (Apache 2.0, OpenCV Zoo)

    pip install onnx numpy
    python3 tools/make_face_model.py yunet.onnx sface.onnx src/resources/face/face.sgm

Batch normalisation is folded into the layers before it and the SFace weights are stored as 8-bit
numbers with one scale per output channel, so the file is a quarter of the size. src/core/faceengine.cpp
reads the format:

  "SGFACE1\\n"  u32 number of nets
  net:  f32 mean, f32 scale, u32 number of ops, ops, u32 number of outputs, u32 tensor per output
  op:   9 x i32: type, in0, in1, channels in, channels out, kernel, stride, pad, groups; then its numbers
        (tensor 0 is the input, op number i makes tensor i + 1)
        1 conv / 7 fully connected: i32 bits; f32 scale[out] and i8 weights (8) or f32 weights (32); f32 bias[out]
        2 prelu: f32 slope[out]   3 relu   4 max-pool 2x2   5 upsample x2 (nearest)   6 add
"""
import struct
import sys

import numpy as np
import onnx
from onnx import numpy_helper

CONV, PRELU, RELU, POOL, UP, ADD, FC = 1, 2, 3, 4, 5, 6, 7


class Net:
    def __init__(self, path, mean, scale, bits):
        g = onnx.load(path).graph
        self.mean, self.scale, self.bits = mean, scale, bits
        self.w = {t.name: numpy_helper.to_array(t).astype(np.float32) for t in g.initializer}
        self.ops = []          # [type, in0, in1, cin, cout, k, stride, pad, groups, weights, bias]
        self.ids = {}          # tensor name -> number
        self.outputs = {}
        for i in g.input:
            if i.name not in self.w:
                self.ids[i.name] = 0
                break
        for n in g.node:
            self.node(n)

    def add(self, out, op):
        self.ops.append(op)
        self.ids[out] = len(self.ops)

    def node(self, n):
        a = {x.name: onnx.helper.get_attribute_value(x) for x in n.attribute}
        w, src = self.w, self.ids.get(n.input[0])
        cout = self.ops[src - 1][4] if src else 3
        if n.op_type == "Conv":
            weight = w[n.input[1]]
            bias = w[n.input[2]] if len(n.input) > 2 else np.zeros(weight.shape[0], np.float32)
            group = a["group"]
            assert a["pads"][0] == a["pads"][3] and a["strides"][0] == a["strides"][1]
            self.add(n.output[0], [CONV, src, -1, weight.shape[1] * group, weight.shape[0], weight.shape[2],
                                   a["strides"][0], a["pads"][0], group, weight.copy(), bias.copy()])
        elif n.op_type == "BatchNormalization":
            gamma, beta, mean, var = (w[x].astype(np.float64) for x in n.input[1:5])
            k = gamma / np.sqrt(var + a["epsilon"])
            shift = beta - mean * k
            op = self.ops[src - 1]
            if op[0] in (CONV, FC):
                op[9] = (op[9] * k.reshape([-1] + [1] * (op[9].ndim - 1))).astype(np.float32)
                op[10] = (op[10] * k + shift).astype(np.float32)
                self.ids[n.output[0]] = src
            else:              # after an activation: a 1x1 convolution per channel
                c = len(k)
                self.add(n.output[0], [CONV, src, -1, c, c, 1, 1, 0, c, k.reshape(-1, 1, 1, 1).astype(np.float32),
                                       shift.astype(np.float32)])
        elif n.op_type == "PRelu":
            self.add(n.output[0], [PRELU, src, -1, cout, cout, 0, 1, 0, 1, w[n.input[1]].reshape(-1), None])
        elif n.op_type == "Relu":
            self.add(n.output[0], [RELU, src, -1, cout, cout, 0, 1, 0, 1, None, None])
        elif n.op_type == "MaxPool":
            assert a["kernel_shape"] == [2, 2] and a["strides"] == [2, 2]
            self.add(n.output[0], [POOL, src, -1, cout, cout, 2, 2, 0, 1, None, None])
        elif n.op_type == "Resize":
            self.add(n.output[0], [UP, src, -1, cout, cout, 0, 1, 0, 1, None, None])
        elif n.op_type == "Add":
            self.add(n.output[0], [ADD, src, self.ids[n.input[1]], cout, cout, 0, 1, 0, 1, None, None])
        elif n.op_type == "Gemm":
            weight = w[n.input[1]]
            self.add(n.output[0], [FC, src, -1, weight.shape[1], weight.shape[0], 0, 1, 0, 1, weight.copy(), w[n.input[2]].copy()])
        elif n.op_type in ("Sub", "Mul", "Dropout", "Flatten", "Transpose", "Reshape", "Sigmoid"):
            self.ids[n.output[0]] = src        # done by the engine (input scaling, sigmoid) or only a change of layout
        else:
            raise SystemExit("unsupported layer " + n.op_type)

    def write(self, outputs):
        b = struct.pack("<ffI", self.mean, self.scale, len(self.ops))
        for op in self.ops:
            b += struct.pack("<9i", *op[:9])
            if op[0] in (CONV, FC):
                weight = op[9].reshape(op[4], -1)
                # one number per channel gains nothing from 8 bits
                bits = self.bits if weight.shape[1] > 1 else 32
                b += struct.pack("<i", bits)
                if bits == 8:
                    s = np.maximum(np.abs(weight).max(axis=1), 1e-12) / 127.0
                    b += s.astype("<f4").tobytes() + np.rint(weight / s[:, None]).astype(np.int8).tobytes()
                else:
                    b += weight.astype("<f4").tobytes()
                b += op[10].astype("<f4").tobytes()
            elif op[0] == PRELU:
                b += op[9].astype("<f4").tobytes()
        return b + struct.pack("<I", len(outputs)) + b"".join(struct.pack("<I", self.ids[o]) for o in outputs)


def main():
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    yunet = Net(sys.argv[1], 0.0, 1.0, 32)
    sface = Net(sys.argv[2], 127.5, 1 / 128.0, 8)
    data = b"SGFACE1\n" + struct.pack("<I", 2)
    data += yunet.write(["%s_%d" % (n, s) for s in (8, 16, 32) for n in ("cls", "obj", "bbox", "kps")])
    data += sface.write(["fc1"])
    with open(sys.argv[3], "wb") as f:
        f.write(data)
    print("%s: %.1f MB, %d + %d layers" % (sys.argv[3], len(data) / 1e6, len(yunet.ops), len(sface.ops)))


if __name__ == "__main__":
    main()
