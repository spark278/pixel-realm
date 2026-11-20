"""Animates a still character by cutting it into parts and moving the parts (no AI frames).

Run with ComfyUI's Python (Pillow + numpy). Used as a module by the art scripts:

    from rig import Rig
    rig = Rig(sprite, head_bottom=..., shoulder_y=..., hip_y=..., torso_left=..., torso_right=..., center_x=...)
    frames = rig.walk(frames=8, lift=3, bob=1, arm_swing=2)
    frames = rig.idle(frames=4)

Parts (front view): head (above head_bottom), arms (outside the torso columns), legs (below hip_y,
split at center_x) and torso (the rest). Legs and arms are cut with a few pixels of overlap into the
torso, so when the body bobs no gaps appear. Everything moves by whole pixels: the art stays crisp.
Draw order: back leg, front leg, torso, arms, head.
"""
import math

import numpy as np


class Rig:
    def __init__(self, sprite, head_bottom, shoulder_y, hip_y, torso_left, torso_right, center_x, overlap=3, pad=6):
        """sprite: HxWx4 uint8 RGBA, transparent background."""
        a = np.asarray(sprite, np.uint8)
        self.pad = pad
        # Room around the sprite so moved parts never fall off the canvas.
        self.base = np.zeros((a.shape[0] + 2 * pad, a.shape[1] + 2 * pad, 4), np.uint8)
        self.base[pad:-pad, pad:-pad] = a
        h, w = self.base.shape[:2]
        hb, sh, hip = head_bottom + pad, shoulder_y + pad, hip_y + pad
        tl, tr, cx = torso_left + pad, torso_right + pad, center_x + pad
        opaque = self.base[..., 3] > 0
        ys, xs = np.mgrid[0:h, 0:w]

        def part(mask):
            p = np.zeros_like(self.base)
            p[mask & opaque] = self.base[mask & opaque]
            return p

        self.head = part(ys < hb)
        self.arm_l = part((ys >= sh - overlap) & (xs < tl) & (ys < hip + 2 * overlap + 6))
        self.arm_r = part((ys >= sh - overlap) & (xs > tr) & (ys < hip + 2 * overlap + 6))
        self.leg_l = part((ys >= hip - overlap) & (xs < cx) & (xs >= tl - 1))
        self.leg_r = part((ys >= hip - overlap) & (xs >= cx) & (xs <= tr + 1))
        arms = (xs < tl) | (xs > tr)
        self.torso = part((ys >= hb) & (ys < hip) & ~(arms & (ys >= sh - overlap)))
        # Torso keeps its bottom rows too, so the hips stay drawn when a leg lifts.
        self.torso = np.maximum(self.torso, part((ys >= hip) & (ys < hip + overlap) & ~arms))

    @staticmethod
    def _shift(img, dx, dy):
        out = np.zeros_like(img)
        h, w = img.shape[:2]
        sx0, sx1 = max(0, -dx), min(w, w - dx)
        sy0, sy1 = max(0, -dy), min(h, h - dy)
        out[sy0 + dy:sy1 + dy, sx0 + dx:sx1 + dx] = img[sy0:sy1, sx0:sx1]
        return out

    @staticmethod
    def _over(dst, src):
        m = src[..., 3] > 0
        dst[m] = src[m]
        return dst

    def pose(self, body_dy=0, head_dy=0, leg_l=(0, 0), leg_r=(0, 0), arm_l=(0, 0), arm_r=(0, 0)):
        out = np.zeros_like(self.base)
        # The raised leg is the one "in front"; draw the other first.
        legs = [(self.leg_l, leg_l), (self.leg_r, leg_r)]
        legs.sort(key=lambda p: -p[1][1])  # larger dy (lower foot) first
        for img, (dx, dy) in legs:
            self._over(out, self._shift(img, dx, dy))
        self._over(out, self._shift(self.torso, 0, body_dy))
        self._over(out, self._shift(self.arm_l, arm_l[0], body_dy + arm_l[1]))
        self._over(out, self._shift(self.arm_r, arm_r[0], body_dy + arm_r[1]))
        self._over(out, self._shift(self.head, 0, body_dy + head_dy))
        return out

    def walk(self, frames=8, lift=3, bob=1, arm_swing=2):
        """Front-view walk cycle: legs lift in turn, the body rises on the passing pose, arms swing opposite."""
        out = []
        for f in range(frames):
            t = f / frames * 2 * math.pi
            s = math.sin(t)
            lift_l = round(max(0.0, s) * lift)
            lift_r = round(max(0.0, -s) * lift)
            body = -round(abs(s) * bob)  # up while a leg passes, down on contact
            swing = round(s * arm_swing)
            out.append(self.pose(body_dy=body, head_dy=0,
                                 leg_l=(0, -lift_l), leg_r=(0, -lift_r),
                                 arm_l=(0, -max(0, -swing)), arm_r=(0, -max(0, swing))))
        return out

    def idle(self, frames=4, breath=1):
        """Breathing: shoulders and head sink one pixel and come back."""
        dys = [0, 0, breath, breath][:frames]
        return [self.pose(body_dy=dy, arm_l=(0, 0), arm_r=(0, 0)) for dy in dys]
