"""kwdt: the kw-rtos devicetree generator (used by scripts/kwdtgen.py). Standard library only."""

VERSION = 2


class DtError(Exception):
    """An error in the input, reported as file:line: error: text."""

    def __init__(self, msg, loc=None):
        Exception.__init__(self, msg)
        self.msg = msg
        self.loc = loc

    def __str__(self):
        if self.loc:
            return "%s:%d: error: %s" % (self.loc[0], self.loc[1], self.msg)
        return "error: %s" % self.msg

