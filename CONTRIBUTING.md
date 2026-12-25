# Contributing

Bug reports, ideas and pull requests are welcome.

## Report a bug

Open an [issue](https://github.com/InnovatorRobot/ZoneGuard-AI/issues) with what you
did, what happened, what you expected, and your system. **Don't attach pictures or
video of people who have not agreed to it**, and remove passwords from camera
addresses. For security problems, see [SECURITY.md](SECURITY.md).

## Change the code

1. Create a branch from `main`.
2. Make the change and add a test that fails without it.
3. Run the checks for the part you changed:

   | Part | Checks |
   |---|---|
   | C++ (`src/`) | see [Tests](README.md#tests) |
   | New app (`desktop/`) | `npm run check`, `npm test` and `npm run test:app` in `desktop/` |
   | Python (`tools/`, `tests/`) | `ruff check tools tests` and `ruff format tools tests` |

4. Open a pull request that says what changes for the user. GitHub runs all checks again.

Tests use stand-in models, so they can't show whether falls are found more or less
often. If you change a model, a limit or the fall confirmation, say how you measured
it, like [docs/detector-thresholds.md](docs/detector-thresholds.md) does.

Don't commit model files, videos of people or camera addresses.

Contributions are published under the [licence of this project](LICENSE). If you add a
library, model, font, picture or code from somewhere else, add it with its licence to
[THIRD_PARTY.md](THIRD_PARTY.md).
