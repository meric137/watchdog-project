# Submission files

The submission archive contains the final `main` commit from the public
repository. Keep the repository public until grading is complete.
[GitHub repository](https://github.com/meric137/watchdog-project)

- `src/`, `include/`, `workers/`, and `Makefile` contain the C project.
- `README.md` describes installation, operation, and testing.
- `tests/` contains the Linux integration tests.
- `docs/test-results.txt` records the build and test run.
- `docs/sample-log.txt` contains a log from an actual run.
- `docs/REPORT.pdf` contains the design, contribution table, and Git history
  snapshot. The commit that adds the final report follows that snapshot.

The assignment specifies a group of three. This project was prepared by one
student. Instructor approval for an individual submission had yet to be
obtained when the report was prepared.

## Reproduce the archive from the final commit

```sh
git archive --format=zip --prefix=watchdog-project/ \
  -o watchdog-project-submission.zip HEAD
```
