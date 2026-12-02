# Decision Records

Use this directory for project decisions that need local history and are not yet
fully encoded in source or the main guideline files.

Create a record when:

- the YAML spec dialect gains or drops a construct;
- the generated code shape (model/validator surface) changes in a breaking way;
- a new output language or generator is added or an existing one deprecated;
- the JSON adapter selection model changes;
- a build/packaging contract changes (e.g. CMake targets or options, required
  external tools).

Template:

```markdown
# Decision: short title

Date: YYYY-MM-DD
Source: issue / pull request / discussion link
Status: proposed | accepted | superseded

## Decision

...

## Consequences

...

## Guideline Updates

...
```

When implemented, update the relevant guideline and leave the record as history.
