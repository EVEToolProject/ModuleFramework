# ModuleFramework

Follow the approved [central AGENTS.md](https://github.com/EVEToolProject/master/blob/master/AGENTS.md) on `master` and its Architecture and Module system documents.

This repository provides generic module infrastructure, not EVE or GTK integration.

## Git merge policy

Merge only with explicit approval. Integrate feature branches into `master` only with an explicit two-parent merge commit (`git merge --no-ff <feature-branch>` or GitHub **Create a merge commit**). Do not use squash, rebase-and-merge, or fast-forward integration into `master`. Preserve the original feature commits and ancestry; each completed feature integration appears as one merge commit in the first-parent history of `master`. Use `git log --first-parent --oneline master` for the mainline history and `git log --graph --oneline --all` for the full history. This user-approved policy supersedes the former squash-only rule while the central documentation update is pending.

The coding style below is intentionally duplicated from the [central CodingStyle.md](https://github.com/EVEToolProject/master/blob/master/docs/CodingStyle.md). Keep all copies identical.

## Mandatory C++ coding style

- Always use explicit `this->` when accessing non-static data members or calling non-static member functions of the current object, including inherited members. Qualify static members with their class name.
- Do not use member-specific naming prefixes or suffixes (e.g. `m_`, leading or trailing underscores). Explicit `this->` makes them redundant.
- Use fully namespace-qualified names, even inside the declaring namespace. Never use `using namespace` or using declarations. The only permitted use of `using` is a type alias that gives a descriptive, domain-specific name to an instantiated standard-library template container (e.g. `using CharacterIds = std::vector<CharacterId>;`); never use aliases merely to shorten qualified names. Long names and lines caused by qualification are not style defects; address the underlying architecture separately if needed.
- All new code must follow these rules, even in nonconforming legacy classes or modules. Existing code may be corrected opportunistically, but do not spend time or tokens on style-only rewrites unless explicitly requested, including during migration. Existing identifiers may be referenced without renaming them.
- No new `friend`, `throw` or exception-based behavior without explicit approval of each use, including potential exception call sites.
