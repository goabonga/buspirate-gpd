# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Chris <goabonga@pm.me>

"""A terminal just good enough to know what a curses program shows: it
applies the output written for xterm to a grid of characters, without the
colours."""

import re

CSI = re.compile(r"\x1b\[([?>=]?)([0-9;]*)([@-~])")


class Screen:
    def __init__(self, rows, columns):
        self.rows, self.columns = rows, columns
        self.cells = [[" "] * columns for _ in range(rows)]
        self.y = self.x = 0
        self.top, self.bottom = 0, rows - 1
        self.last = " "
        self.pending = ""
        self.saved = (0, 0)

    def lines(self):
        return ["".join(row).rstrip() for row in self.cells]

    def text(self):
        return "\n".join(self.lines())

    def find(self, needle):
        """The (row, column) of the first occurrence of needle, or None."""
        for y, line in enumerate(self.lines()):
            x = line.find(needle)
            if x >= 0:
                return y, x
        return None

    def feed(self, data):
        text = self.pending + data.decode("utf-8", "replace")
        self.pending = ""
        at = 0
        while at < len(text):
            char = text[at]
            if char == "\x1b":
                used = self.escape(text, at)
                if not used:
                    self.pending = text[at:]
                    return
                at += used
                continue
            at += 1
            if char == "\r":
                self.x = 0
            elif char == "\n":
                self.down()
            elif char == "\b":
                self.x = max(0, min(self.x, self.columns - 1) - 1)
            elif char == "\t":
                self.x = min(self.columns - 1, (min(self.x, self.columns - 1) // 8 + 1) * 8)
            elif char >= " ":
                self.put(char)

    def put(self, char):
        if self.x >= self.columns:
            self.x = 0
            self.down()
        self.cells[self.y][self.x] = char
        self.x += 1
        self.last = char

    def down(self):
        if self.y == self.bottom:
            del self.cells[self.top]
            self.cells.insert(self.bottom, [" "] * self.columns)
        elif self.y < self.rows - 1:
            self.y += 1

    def escape(self, text, at):
        """Applies the sequence at text[at]; returns its length, 0 when it is
        not complete yet."""
        if at + 1 >= len(text):
            return 0
        kind = text[at + 1]
        if kind == "[":
            match = CSI.match(text, at)
            if not match:
                return 0 if len(text) - at < 32 else 2
            if not match.group(1):
                self.csi(match.group(3), [int(n) if n else 0 for n in match.group(2).split(";")])
            return match.end() - at
        if kind in "()":
            return 3 if at + 2 < len(text) else 0
        if kind == "]":
            end = text.find("\x07", at)
            return end - at + 1 if end >= 0 else 0
        if kind == "7":
            self.saved = (self.y, self.x)
        elif kind == "8":
            self.y, self.x = self.saved
        if kind == "M":
            if self.y == self.top:
                del self.cells[self.bottom]
                self.cells.insert(self.top, [" "] * self.columns)
            else:
                self.y = max(0, self.y - 1)
        return 2

    def csi(self, final, numbers):
        first = numbers[0]
        count = first or 1
        row = self.cells[self.y]
        # The cursor waits past the last column for the next character.
        if final != "b":
            self.x = min(self.x, self.columns - 1)
        if final in "Hf":
            self.y = min(self.rows, count) - 1
            self.x = min(self.columns, (numbers[1] if len(numbers) > 1 else 0) or 1) - 1
        elif final == "A":
            self.y = max(0, self.y - count)
        elif final == "B":
            self.y = min(self.rows - 1, self.y + count)
        elif final == "C":
            self.x = min(self.columns - 1, self.x + count)
        elif final == "D":
            self.x = max(0, self.x - count)
        elif final == "Z":
            for _ in range(count):
                self.x = max(0, (self.x - 1) // 8 * 8)
        elif final == "I":
            for _ in range(count):
                self.x = min(self.columns - 1, (self.x // 8 + 1) * 8)
        elif final == "G":
            self.x = min(self.columns, count) - 1
        elif final == "d":
            self.y = min(self.rows, count) - 1
        elif final == "K":
            start, end = ((self.x, self.columns), (0, self.x + 1), (0, self.columns))[first]
            row[start:end] = [" "] * (end - start)
        elif final == "J":
            if first == 0:
                row[self.x:] = [" "] * (self.columns - self.x)
                below = range(self.y + 1, self.rows)
            elif first == 1:
                row[:self.x + 1] = [" "] * (self.x + 1)
                below = range(0, self.y)
            else:
                below = range(0, self.rows)
            for y in below:
                self.cells[y] = [" "] * self.columns
        elif final == "X":
            end = min(self.columns, self.x + count)
            row[self.x:end] = [" "] * (end - self.x)
        elif final == "b":
            for _ in range(count):
                self.put(self.last)
        elif final == "@":
            row[self.x:self.x] = [" "] * count
            del row[self.columns:]
        elif final == "P":
            del row[self.x:self.x + count]
            row.extend([" "] * (self.columns - len(row)))
        elif final == "L" and self.top <= self.y <= self.bottom:
            for _ in range(count):
                del self.cells[self.bottom]
                self.cells.insert(self.y, [" "] * self.columns)
        elif final == "M" and self.top <= self.y <= self.bottom:
            for _ in range(count):
                del self.cells[self.y]
                self.cells.insert(self.bottom, [" "] * self.columns)
        elif final == "S":
            for _ in range(count):
                del self.cells[self.top]
                self.cells.insert(self.bottom, [" "] * self.columns)
        elif final == "T":
            for _ in range(count):
                del self.cells[self.bottom]
                self.cells.insert(self.top, [" "] * self.columns)
        elif final == "r":
            self.top = count - 1
            self.bottom = ((numbers[1] if len(numbers) > 1 else 0) or self.rows) - 1
            self.y = self.x = 0
