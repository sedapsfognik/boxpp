"""The one error a spec can raise.

Every spec reader raises a SpecError (or a subclass) whose message names the
spec and the key; a generator's command line prints it to stderr and exits 1.
It is a ValueError, so code that catches ValueError keeps working.
"""


class SpecError(ValueError):
    """A spec is wrong: the message says where and what the right form is."""
