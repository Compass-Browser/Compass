// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import type {EaselObject} from './easel.mojom-webui.js';

export interface Point {
  x: number;
  y: number;
}

export interface Rect {
  x: number;
  y: number;
  width: number;
  height: number;
}

export function rectOf(object: EaselObject): Rect {
  return {
    x: object.x,
    y: object.y,
    width: object.width,
    height: object.height,
  };
}

// The box an object takes on the board: its own, or, when it's turned, the
// smallest upright one around it.
export function boundsOf(object: EaselObject): Rect {
  const rotation = object.rotation || 0;
  if (rotation === 0) {
    return rectOf(object);
  }
  const radians = rotation * Math.PI / 180;
  const cos = Math.abs(Math.cos(radians));
  const sin = Math.abs(Math.sin(radians));
  const width = object.width * cos + object.height * sin;
  const height = object.width * sin + object.height * cos;
  const c = centerOf(rectOf(object));
  return {x: c.x - width / 2, y: c.y - height / 2, width, height};
}

export function centerOf(rect: Rect): Point {
  return {x: rect.x + rect.width / 2, y: rect.y + rect.height / 2};
}

// |point| turned |degrees| clockwise (on screen, where y grows down) around
// the origin.
export function rotatePoint(point: Point, degrees: number): Point {
  if (degrees === 0) {
    return point;
  }
  const radians = degrees * Math.PI / 180;
  const cos = Math.cos(radians);
  const sin = Math.sin(radians);
  return {
    x: point.x * cos - point.y * sin,
    y: point.x * sin + point.y * cos,
  };
}

export function unionRects(rects: Rect[]): Rect|null {
  if (rects.length === 0) {
    return null;
  }
  let left = Infinity;
  let top = Infinity;
  let right = -Infinity;
  let bottom = -Infinity;
  for (const r of rects) {
    left = Math.min(left, r.x);
    top = Math.min(top, r.y);
    right = Math.max(right, r.x + r.width);
    bottom = Math.max(bottom, r.y + r.height);
  }
  return {x: left, y: top, width: right - left, height: bottom - top};
}

export function rectFromPoints(a: Point, b: Point): Rect {
  return {
    x: Math.min(a.x, b.x),
    y: Math.min(a.y, b.y),
    width: Math.abs(a.x - b.x),
    height: Math.abs(a.y - b.y),
  };
}

export function intersects(a: Rect, b: Rect): boolean {
  return a.x <= b.x + b.width && b.x <= a.x + a.width &&
      a.y <= b.y + b.height && b.y <= a.y + a.height;
}

export function distance(a: Point, b: Point): number {
  return Math.hypot(a.x - b.x, a.y - b.y);
}

// A smooth path through a stroke's points (x, y pairs): quadratic curves
// through the midpoints, so the pen's samples don't show as corners.
export function strokePath(points: number[]): string {
  const n = Math.floor(points.length / 2);
  if (n === 0) {
    return '';
  }
  const x = (i: number) => points[2 * i] ?? 0;
  const y = (i: number) => points[2 * i + 1] ?? 0;
  const round = (v: number) => Math.round(v * 100) / 100;
  if (n === 1) {
    // A dot: a zero-length line with round caps.
    return `M${round(x(0))} ${round(y(0))}l0.01 0`;
  }
  const parts = [`M${round(x(0))} ${round(y(0))}`];
  for (let i = 1; i < n - 1; i++) {
    const mx = (x(i) + x(i + 1)) / 2;
    const my = (y(i) + y(i + 1)) / 2;
    parts.push(`Q${round(x(i))} ${round(y(i))} ${round(mx)} ${round(my)}`);
  }
  parts.push(`L${round(x(n - 1))} ${round(y(n - 1))}`);
  return parts.join('');
}

// An arrow from (x1, y1) to (x2, y2): its line, stopping short of the tip so
// round caps don't poke through, and its filled head.
export function arrowGeometry(
    points: number[], strokeWidth: number): {line: string, head: string} {
  const [x1 = 0, y1 = 0, x2 = 0, y2 = 0] = points;
  const angle = Math.atan2(y2 - y1, x2 - x1);
  const length = Math.hypot(x2 - x1, y2 - y1);
  const headLength = Math.min(Math.max(12, strokeWidth * 4), length * 0.6);
  const spread = Math.PI / 7;
  const hx1 = x2 - headLength * Math.cos(angle - spread);
  const hy1 = y2 - headLength * Math.sin(angle - spread);
  const hx2 = x2 - headLength * Math.cos(angle + spread);
  const hy2 = y2 - headLength * Math.sin(angle + spread);
  const shorten = headLength * 0.7;
  const lx = x2 - shorten * Math.cos(angle);
  const ly = y2 - shorten * Math.sin(angle);
  return {
    line: `M${x1} ${y1}L${lx} ${ly}`,
    head: `M${x2} ${y2}L${hx1} ${hy1}L${hx2} ${hy2}Z`,
  };
}

// Points of a shape scaled from its old box size to its new one.
export function scalePoints(
    points: number[], sx: number, sy: number): number[] {
  return points.map((v, i) => i % 2 === 0 ? v * sx : v * sy);
}

// A stroke (absolute board points) as an object's box and points relative
// to it, with room for the line's width.
export function boxAround(
    points: number[], pad: number): {box: Rect, points: number[]} {
  let left = Infinity;
  let top = Infinity;
  let right = -Infinity;
  let bottom = -Infinity;
  for (let i = 0; i + 1 < points.length; i += 2) {
    const x = points[i] ?? 0;
    const y = points[i + 1] ?? 0;
    left = Math.min(left, x);
    right = Math.max(right, x);
    top = Math.min(top, y);
    bottom = Math.max(bottom, y);
  }
  left -= pad;
  top -= pad;
  right += pad;
  bottom += pad;
  return {
    box: {x: left, y: top, width: right - left, height: bottom - top},
    points: points.map((v, i) => i % 2 === 0 ? v - left : v - top),
  };
}

// How far |p| is from the segment |a|-|b|.
export function distanceToSegment(p: Point, a: Point, b: Point): number {
  const dx = b.x - a.x;
  const dy = b.y - a.y;
  const length2 = dx * dx + dy * dy;
  const t = length2 === 0 ?
      0 :
      Math.max(0, Math.min(1, ((p.x - a.x) * dx + (p.y - a.y) * dy) / length2));
  return distance(p, {x: a.x + t * dx, y: a.y + t * dy});
}

// The eraser (issue #44): whether |p| (a board point) is within |reach| of a
// shape's line: a stroke's or an arrow's path, a rectangle's or an ellipse's
// outline (|kind| 1 rectangle, 2 circle, 3 arrow, 4 freehand, as ShapeKind),
// in a box at |rect| turned by |rotation| degrees around its center, with
// |points| relative to the box.
export function shapeNear(
    kind: number, rect: Rect, rotation: number, points: number[],
    strokeWidth: number, p: Point, reach: number): boolean {
  const center = centerOf(rect);
  const turned = rotatePoint({x: p.x - center.x, y: p.y - center.y}, -rotation);
  const local = {x: turned.x + rect.width / 2, y: turned.y + rect.height / 2};
  const near = reach + strokeWidth / 2;
  switch (kind) {
    case 1: {
      const corners = [
        {x: 0, y: 0},
        {x: rect.width, y: 0},
        {x: rect.width, y: rect.height},
        {x: 0, y: rect.height},
      ];
      return corners.some(
          (a, i) => distanceToSegment(local, a, corners[(i + 1) % 4]!) <= near);
    }
    case 2: {
      const rx = Math.max(rect.width / 2, 0.5);
      const ry = Math.max(rect.height / 2, 0.5);
      const dx = (local.x - rect.width / 2) / rx;
      const dy = (local.y - rect.height / 2) / ry;
      // How far from the outline, roughly, along the ellipse's radius.
      return Math.abs(Math.hypot(dx, dy) - 1) * Math.min(rx, ry) <= near;
    }
    case 3:
    case 4: {
      if (points.length === 2) {
        return distance(local, {x: points[0]!, y: points[1]!}) <= near;
      }
      for (let i = 0; i + 3 < points.length; i += 2) {
        const a = {x: points[i]!, y: points[i + 1]!};
        const b = {x: points[i + 2]!, y: points[i + 3]!};
        if (distanceToSegment(local, a, b) <= near) {
          return true;
        }
      }
      return false;
    }
    default:
      return false;
  }
}
