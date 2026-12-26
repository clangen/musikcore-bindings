# Binding guidance

- **The most important rule of binding API design is to make the API easy to use correctly and hard to use incorrectly.** Aim for a pit of success, where the most natural call is also the correct and safe one. Use types, named operations, and validation to prevent mistakes with identifiers, units, options, ownership, and lifetimes. Keep necessary flexibility, such as custom metadata keys, behind explicit opt-ins. Review how callers could misuse every new public API and test meaningful safeguards. [Scott Meyers on interface design](https://www.oreilly.com/library/view/97-things-every/9780596809515/ch55.html) · [Rico Mariani on the pit of success](https://ricomariani.medium.com/the-pit-of-success-cfefc6cb64c8)
- Give each language or runtime its own top-level directory, with `bindings/` for the reusable package and `example/` for a runnable consumer. Keep shared repository guidance here and language-specific guidance within that language directory.
- Design each language binding for its callers. Follow the language's naming, ownership, error handling, documentation, and package conventions rather than translating the C API literally.
- Use the caller’s context for live engine operations. Never substitute a process-wide or default context.
- Keep the public C ABI as the native boundary. Use the C++ wrapper to understand contracts and semantic decisions, not as an API to port directly.
- Give constants, enums, and other redefined C declarations idiomatic names in the target language. Keep original names in the raw FFI escape hatch.
- Write public API documentation in simple, human-readable language. Explain when to use an API, ownership and lifetime requirements, callback execution, and meaningful failure cases. Include short usage examples where they help.
- Keep bindings independent of UI frameworks and async runtimes unless an integration explicitly requires one.
- Make resource cleanup, thread affinity, cancellation, and callback lifetimes safe and explicit. Preserve native error categories and diagnostics.
- Add meaningful tests for ownership, error paths, asynchronous completion, cancellation, and subsystem integration as bindings are added. Explain what each test protects.
- Keep application-specific presentation and state in examples, not in reusable bindings.
- Select a build profile at setup. Express platform, architecture and toolchain differences in configuration, including flags, dependencies, recipe choices and packaging. Shared build steps and recipes consume the selected configuration without branching on the platform.
- Keep generated declarations, native SDKs, build artifacts, and test profiles out of version control.

- Keep maintained binding and glue code easy for humans to read, even when generated or repetitive. Use normal target-language formatting, blank lines between distinct steps, and concise comments at ownership or callback handoffs. Avoid packed statements and dense one-line declarations. Keep machine-generated raw declarations separate from the maintained wrapper.
- When a language has a standard formatter, check in an explicit formatter configuration and run it for maintained source. Include a formatting check in that language's validation workflow so contributors and automation use the same style.
- Always call the music library a “library”. Never call it a “catalog” in identifiers, filenames, comments, diagnostics, UI text, tests, examples or documentation. This includes local and remote libraries, their databases and their views.
- Refer to the reusable library as `musikcore` in examples and call sites. Avoid generic aliases such as `engine` that hide which library a caller is using.
