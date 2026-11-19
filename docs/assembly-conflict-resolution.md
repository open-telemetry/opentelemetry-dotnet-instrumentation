# Assembly Conflict Resolution

OpenTelemetry .NET Automatic Instrumentation ships its own dependencies
(for example, `OpenTelemetry.dll`, `System.Diagnostics.DiagnosticSource.dll`).
When an instrumented application has the same dependencies at different
versions, a conflict can arise. This document explains how the
instrumentation resolves such conflicts, what the runtime mechanics behind
this are, and what limitations to be aware of.

## How .NET resolves assemblies

Understanding the runtime's assembly-loading pipeline is essential to
understanding why the instrumentation does what it does.

### .NET

On .NET (Core), the assembly-loading subsystem is built around
`AssemblyLoadContext` (ALC). There are two important concepts:

| Concept | Description |
| --- | --- |
| **Default ALC** | The main context that the runtime creates to load application. All application assemblies listed in the Trusted Platform Assemblies (TPA) list are loaded here automatically. |
| **Custom ALC** | A user-created context that can load assemblies independently, providing isolation from the Default ALC. |

#### Assembly binding

Assembly binding happens **once per `AssemblyRef`**: once a reference is
bound to a concrete assembly, the result is cached and no resolution
callbacks fire for that reference again.

#### Resolution order

When code triggers an assembly reference, the runtime first checks
whether the assembly is **already loaded** in the ALC of the assembly
that has the `AssemblyRef` being resolved, at the requested version or
higher. If a match is found, that instance is used immediately and no
further steps run. If an assembly is missing or a same-named assembly
is loaded but at a lower version, the match fails and resolution
continues.

Next, the runtime invokes the current ALC's **`Load()` method**. For the
Default ALC this performs a TPA list lookup. For a custom ALC this calls
the user-provided override. If `Load()` returns an assembly, resolution
stops.

If the current ALC is a custom context and `Load()` returned `null`, the
runtime **falls back to the Default ALC** and checks the TPA list.

If the assembly is still not found, the following events fire in order:

1. **`AssemblyLoadContext.Default.Resolving`**
2. **Custom ALC `Resolving`** (skipped when the current context is the
   Default ALC)
3. **`AppDomain.CurrentDomain.AssemblyResolve`**

This order is important for the assembly conflict resolution
strategies: the custom ALC's `Load()` method provides the earliest
opportunity to supply an assembly when loading to a custom context,
while `Default.Resolving` is the earliest event-based callback for
the Default ALC. Note that
`AppDomain.CurrentDomain.AssemblyResolve` also receives a built-in
handler that automatically resolves co-located dependencies from the
same directory — so subscribing to it may not always be reliable.

#### Key property: type isolation

The same assembly loaded into two different ALCs produces **distinct
types**, with key practical consequences:

- **Shared-state drift**: Static fields are per-instance. Data shared
  through static fields (for example, `System.Diagnostics.Activity.Current`)
  must come from a single assembly instance — otherwise different parts
  of the application will see different state.
- **Cast failures**: Types loaded from different ALC instances of the
  same assembly cannot be cast to each other, even if they have
  identical signatures.

#### Loading restrictions

- If an ALC already contains a same-named assembly at a lower version,
  attempting to load a higher version into the same ALC will fail.
- For the Default ALC, if the TPA list contains a lower version of an
  assembly, loading a higher version will fail. Conversely, if the TPA
  list contains a higher version and a lower version is requested, the
  TPA's higher version is silently used instead.

### .NET Framework

On .NET Framework, assembly loading is scoped to the `AppDomain`.
When the runtime cannot resolve an assembly the
`AppDomain.CurrentDomain.AssemblyResolve` event fires, and handlers
can supply the assembly.

## The problem

The instrumentation may depend on a **higher version** of a shared library
than the version the application was built against. For example:

- The application references `System.Diagnostics.DiagnosticSource` 10.0.0
- The instrumentation requires `System.Diagnostics.DiagnosticSource` 11.0.0

If the lower version loads first, the instrumentation may not work
correctly because it relies on APIs that only exist in the higher
version. Conversely, if the instrumentation's higher version loads, it is
usually backward-compatible and both the application and the
instrumentation work correctly.

The goal is to **ensure the highest version wins** while keeping both
the application and the instrumentation using the **same assembly
instance** to avoid shared-state drift or type cast failures.

## Resolution strategies by deployment mode

### 1. NuGet package deployments (.NET and .NET Framework)

When the instrumentation is added as a NuGet package, the .NET SDK
resolves assembly versions at **build time**. The standard NuGet
version-unification rules guarantee that the highest referenced version
of each dependency is selected for the output. No special runtime
conflict resolution is implemented in this case.

> **Note:** If the application directly references a lower version of a
> shared dependency than the instrumentation requires, the application's
> direct reference takes precedence. This will generate a build-time
> warning and runtime failure when instrumentation tries to resolve
> the assembly.
>
> **Recommendation:** Ensure that your application's direct dependencies
> comply with the instrumentation's minimum version requirements
> for guaranteed compatibility. Upgrade any conflicting direct references
> to at least the versions required by the instrumentation.

#### Assembly redirection for NuGet package deployments

For non-standalone deployments, assembly redirection is
**disabled by default**. Build-time dependency resolution
handles version conflicts, and the instrumentation does not
ship its dependencies alongside the application.

If you choose not to use the instrumentation scripts shipped with the
NuGet package, ensure `OTEL_DOTNET_AUTO_REDIRECT_ENABLED` is either
unset or explicitly set to `false`. Enabling it in a non-standalone
deployment may cause the instrumentation to attempt loading assembly
versions that do not exist in the application's output, leading to a
crash.

### 2. Standalone: Native profiler deployment (.NET and .NET Framework)

When deployed via the native profiler, the instrumentation does not
participate in the build. It is injected into the application at runtime.

#### IL rewriting of assembly references

As each module loads, the native profiler inspects every assembly
reference (`AssemblyRef`) in the module's metadata. If the
instrumentation ships a higher version of that assembly, the profiler
rewrites the reference in-place to point to the higher version. This is
controlled by a version map compiled into the native profiler (see
[`assembly_redirection_net.h`](../src/OpenTelemetry.AutoInstrumentation.Native/assembly_redirection_net.h)
and
[`assembly_redirection_netfx.h`](../src/OpenTelemetry.AutoInstrumentation.Native/assembly_redirection_netfx.h)).

On .NET 10 and later, the profiler also redirects assembly-qualified type names
stored in `UnsafeAccessorTypeAttribute` metadata when those assemblies appear
in the same version map. It considers only parameter and return-value attributes
whose declaring method also has `UnsafeAccessorAttribute`, because that pairing
is what gives `UnsafeAccessorTypeAttribute` its native-reflection meaning. A
missing or lower `Version` is raised to the mapped version; an equal or higher
version is preserved.

> **NOTE**: On .NET, the instrumentation ships the baseline versions of its
> dependencies for each target framework (for example, for `net10.0` the
> 10.0.0 versions, for `net11.0` - 11.0.0, etc.) unless known issues
> (such as vulnerabilities) exist.

After rewriting, the runtime proceeds to resolve the rewritten
reference and follows the [runtime resolution pipeline](#resolution-order).

#### Managed assembly resolver (.NET)

On .NET, the instrumentation subscribes to
`AssemblyLoadContext.Default.Resolving` — the earliest event-based
callback in the [resolution order](#resolution-order) — to reliably
supply an assembly before any other handler runs. Because assembly
references have already been rewritten by the native profiler, this
event normally fires with the instrumentation's exact version,
in which case the resolver knows exactly what to do — decide which
context to load the assembly into:

| Situation | Why it fires | Where we load the assembly |
| --- | --- | --- |
| Assembly is **not** in the TPA list (for example, `OpenTelemetry.dll`) | The runtime has no default location for it | **Default ALC** — no conflict risk |
| Assembly **is** in the TPA list but with a **lower** version | The profiler rewrote the reference to a higher version that the TPA cannot satisfy | **Custom ALC** — loading into the Default ALC would fail because the TPA already provides a lower version |

Note that if the TPA already has the same or a higher version, the runtime
satisfies the reference automatically and the event never fires —
no action is needed.

However, other situations may also trigger the `Resolving` event for
an assembly the instrumentation ships (e.g., programmatic
`Assembly.Load` with an explicit version). To avoid accidentally
satisfying a request that is not ours or one we cannot fulfill, the
resolver validates versions before loading: it only proceeds if the
instrumentation's assembly version is **equal to or higher than**
the requested version. Otherwise, the resolver skips the request
and lets other handlers or the runtime deal with it.

The resolver also sets the custom ALC as the contextual reflection context,
ensuring that reflection-based operations (such as `Assembly.Load` without
an explicit context) use the custom ALC when appropriate.

#### Managed assembly resolver (.NET Framework)

On .NET Framework, the instrumentation subscribes to
`AppDomain.CurrentDomain.AssemblyResolve` and loads the required
assemblies from the instrumentation's home directory using
`Assembly.LoadFrom`. The instrumentation ships the latest supported
versions of its dependencies and the profiler's IL rewriting forces the
application to use these versions.

#### .NET Framework-specific complexities

.NET Framework has additional assembly resolution behaviors that can
affect the instrumentation:

For a focused explanation of the secondary `AppDomain` problem solved by
`OTEL_DOTNET_AUTO_APP_DOMAIN_STRATEGY`, see
[.NET Framework AppDomain Strategy](./netfx-appdomain-strategy.md).

**Global Assembly Cache (GAC) precedence:** For strong-named assemblies,
.NET Framework first determines the final binding identity (after
applying redirects and other policy), then checks the GAC before
`codeBase`, probing, or `AssemblyResolve`. If that resolved identity is
present in the GAC, the runtime loads the GAC copy and the
instrumentation cannot override it. A different version in the GAC does
not by itself take precedence unless the bind was redirected to that
version (for example, by config or IL rewriting).

For automatic redirection to work, there are two specific scenarios
that require the instrumentation's .NET Framework assemblies (in the
`netfx` folder) to also be installed into the GAC:

1. Bytecode instrumentation of assemblies loaded as domain-neutral
2. Assembly redirection for strong-named applications that also ship
   different versions of assemblies included in the `netfx` folder

**`assemblyBinding` redirect configuration:** Application or machine
configuration files (`app.config`, `web.config`, `machine.config`) can
contain `<assemblyBinding>` redirects. These redirects take precedence
over the instrumentation's runtime handlers. If the application has
existing binding redirects that conflict with the instrumentation's
requirements, automatic redirection may fail. Check that no existing
binding redirects prevent redirection to the versions listed in
[`assembly_redirection_netfx.h`](../src/OpenTelemetry.AutoInstrumentation.Native/assembly_redirection_netfx.h).

### 3. Standalone: StartupHook-only deployment (.NET only)

When the native profiler is not attached, the instrumentation relies
solely on the .NET
[startup hook](https://github.com/dotnet/runtime/blob/main/docs/design/features/host-startup-hook.md).
The startup hook and main managed instrumentation share a managed initialization
marker implementation that defaults to `false` in each assembly. After successful
initialization, the OpenTelemetry native profiler rewrites the marker to return
`true` as each module loads, including copies in additional AssemblyLoadContexts
and .NET Framework AppDomains. This also works when the CLR-visible profiler
CLSID identifies a proxy that loads OpenTelemetry. The check never loads or
resolves a native library. Older native profilers that do not rewrite the marker
leave it `false`.
The marker records initialization and module processing; it does not track later
profiler detach. In the main managed assembly, the marker is rewritten alongside
the existing native import mappings on both .NET and .NET Framework. All native
calls continue to use the same active profiler module through those mappings.
Without the native profiler there is no IL rewriting, and without a
NuGet package there is no build-time version resolution.

In this mode the runtime loads the customer application and its
dependencies into the Default ALC automatically. Once they are there,
the instrumentation cannot replace them with higher versions.

**Solution — application isolation:** The startup hook creates an
isolated ALC and:

1. Loads the customer's entry assembly into the isolated ALC.
2. Adjusts the runtime environment so that framework APIs (such as
   `Assembly.Load` and `Assembly.GetEntryAssembly`) resolve correctly
   within the isolated context.
3. Initializes the instrumentation inside the same isolated ALC.
4. For every dependency requested by either the application or the
   instrumentation, the isolated ALC's `Load` method compares the
   version available in the TPA list against the version shipped by
   the instrumentation and **picks the higher one**. Before loading,
   it also validates that the selected version is **equal to or higher
   than** the requested version. If the best available version is still
   lower than what was requested, the instrumentation skips the request
   rather than loading an incompatible version.
5. Invokes the customer's `Main` entry point via reflection, then calls
   `Environment.Exit` to prevent the runtime from re-executing the
   application in the Default ALC.

If setup fails, the isolation is reverted and the runtime falls back to
executing the application normally (unless fail-fast mode is enabled via
`OTEL_DOTNET_AUTO_FAIL_FAST`).

## AdditionalDeps and shared-store workaround

For framework-dependent standalone .NET deployments, this supported workaround
configures the .NET host to include the instrumentation's package dependencies
during application startup with
[`DOTNET_ADDITIONAL_DEPS`](https://learn.microsoft.com/dotnet/core/dependency-loading/understanding-assemblyloadcontext#additional-deps)
and
[`DOTNET_SHARED_STORE`](https://learn.microsoft.com/dotnet/core/deploying/runtime-store).
This makes the runtime aware of those dependencies before the application and
instrumentation begin loading assemblies.

Standalone distributions ship build-time-generated dependency contexts and
scripts that materialize both host-facing directory structures from the
contexts and assemblies already present in the distribution. Choose a
dedicated, writable output directory and run the script before starting the
application:

```sh
"$OTEL_DOTNET_AUTO_HOME/generate-additional-deps.sh" \
  --output /var/lib/otel-dotnet-auto/additional-deps
```

On Windows, run:

```powershell
& "$env:OTEL_DOTNET_AUTO_HOME\generate-additional-deps.ps1" `
    -OutputPath "C:\ProgramData\OpenTelemetry\additional-deps"
```

Configure the application using the paths printed by the script:

```text
DOTNET_ADDITIONAL_DEPS=<output>/AdditionalDeps
DOTNET_SHARED_STORE=<output>/store
```

This workaround is primarily useful when automatic assembly redirection cannot
resolve a conflict or must be disabled. If redirection must be disabled for the
application, configure:

```text
OTEL_DOTNET_AUTO_REDIRECT_ENABLED=false
```

Its limitations are inherent to the .NET host mechanism:

- It applies only to framework-dependent standalone .NET applications. It is
  not used by .NET Framework or self-contained applications. NuGet package
  deployments resolve their dependencies through the application's NuGet
  graph and do not need this script.
- It changes the dependency graph seen by the .NET host, but cannot override
  every explicit or custom assembly-loading decision. Assemblies loaded from
  an explicit file path or by a custom `AssemblyLoadContext` may bypass it.
- The generated store is specific to the architectures, target frameworks,
  and dependency versions in that standalone distribution. Generate it into
  a clean output directory after every instrumentation upgrade; do not combine
  files from different versions.
- The generated dependency graph applies to the entire application. Validate
  the application after enabling it, especially when the application directly
  references different versions of the same dependencies.

If the host still cannot select a compatible version, the final fallback is to
update or copy compatible dependency versions into the application itself.

## Known limitations

The resolution strategies described above cover the majority of cases,
but there are scenarios where they cannot fully control assembly loading.

### Explicit loading into the Default ALC

When code directly uses types from assemblies loaded in the Default ALC,
and those assemblies conflict with versions the instrumentation depends on,
the instrumentation cannot prevent or override that load. As a result, two
copies of the same assembly may be loaded into two different ALCs. Code that
crosses the ALC boundary may encounter type mismatches or shared-state drift
(for example, `System.Diagnostics.Activity.Current` seen from two different
`DiagnosticSource` instances).

This can happen in the following scenarios:

- **Explicit `LoadFromAssemblyPath` or `LoadFrom`**: Code explicitly calls
  `AssemblyLoadContext.Default.LoadFromAssemblyPath` or `Assembly.LoadFrom`
  to load an assembly into the Default ALC.

- **StartupHook-only: `UnsafeAccessorTypeAttribute` reflection (.NET 10+)**:
  Code uses `UnsafeAccessorTypeAttribute` metadata in assemblies loaded in the
  Default ALC; in this case, types bind to the requesting assembly's load
  context.
  Once the runtime resolves a type for a method annotated with
  `UnsafeAccessorAttribute` in the Default ALC, it cannot interact with a
  different version loaded elsewhere.
  StartupHook-only deployment cannot rewrite this metadata because the native
  profiler is not attached.

### StartupHook-only: the customer application is loaded twice

In isolated mode the startup hook loads the customer's entry assembly
into the isolated ALC. However, the .NET runtime has already loaded the
same entry assembly into the Default ALC before the startup hook runs.
This means the entry assembly exists in both contexts. The startup hook
calls `Environment.Exit` after the isolated execution completes to
prevent the runtime from executing the Default-ALC copy, but the
duplicate load itself is unavoidable.

### StartupHook-only: inevitable assembly leakage to the Default ALC

The startup hook runs after the .NET host has already initialized. Any
assemblies loaded before the hook — including the startup hook assembly
itself, its direct dependencies, and any other `DOTNET_STARTUP_HOOKS`
that appear earlier in the list — are already in the Default ALC.
Additionally, assemblies that *must* remain in the Default ALC (such as
`System.Private.CoreLib`) always load there. These assemblies cannot be
controlled by the isolated context.

Note: If the instrumentation is the only startup hook, this is not
typically a problem — the startup hook assembly and its own dependencies
are known and have been validated to be safe in the isolated context.
However, if there are additional startup hooks, conflicts may arise.

### Custom `AssemblyResolve` / `Resolving` handlers in application code

If the application subscribes to `AppDomain.CurrentDomain.AssemblyResolve`
or `AssemblyLoadContext.Default.Resolving` and loads a **different
version** of an assembly that the instrumentation has already resolved,
the behavior is unpredictable:

- If the instrumentation's handler resolved first (assembly binding is
  cached), the application's handler will never fire for that reference.
- If the application's handler runs first (for example, it was
  subscribed before the instrumentation), it may load a version that the
  instrumentation is incompatible with.

This scenario is relatively rare because few applications implement
custom assembly resolution, but it can occur in plugin-based
architectures.

### Native profiler: conflicting version ordering

The native profiler establishes `AssemblyRef` redirection targets as modules
load. Once an `AssemblyRef` has been rewritten to a target version, a later
request for a **higher** version cannot change that target retroactively. The
profiler leaves the later request unchanged and logs the conflict. Runtime
assembly resolution may still satisfy the request, for example when the higher
version is available in the TPA list.

`UnsafeAccessorTypeAttribute` metadata is redirected only when its assembly
qualifier has a missing or lower version; equal or higher versions are left
unchanged.

### Unexpected resolution request for a higher version than available

The instrumentation's assembly resolver may receive a resolution
request for a version of a shared dependency that is higher than what
is available — either in the TPA list or shipped by the
instrumentation. This can occur when:

- Application code programmatically loads an assembly with an explicit version
  (for example, `Assembly.Load(new AssemblyName("..., Version=X.Y.Z.W"))`)
- A plugin loaded by the application has different version requirements
- A third-party library explicitly requests a specific version via reflection

When this happens, the instrumentation skips the request rather than loading an
older, potentially incompatible assembly.

- **Native profiler deployment:** The resolver skips the request and logs an
  informational message. The profiler rewrites all metadata `AssemblyRef` tokens,
  so requests that bypass IL rewriting should be quite rare.
- **StartupHook-only deployment:** The isolated ALC skips the request. Because
  there is no IL rewriting in this mode, such requests are more likely to occur
  from the scenarios mentioned above.

**Recommendation:** If you encounter such failures, and the assembly loading
code is within your control, aligning it with the loading context and
resolution mechanics described in this document can help avoid unintended
interactions. If that is not feasible — for example, when the loading
originates from a third-party component — ensure the required assembly
version is available to the application by adding or upgrading the
dependency. When the required version is present (either in the TPA list
or shipped by the instrumentation), the resolver will be able to satisfy
the request. For framework-dependent standalone deployments, consider the
[AdditionalDeps and shared-store workaround](#additionaldeps-and-shared-store-workaround)
to supply the required version to the runtime before the application starts.

## Troubleshooting

1. **Enable debug logging** — set `OTEL_LOG_LEVEL=debug`. The assembly
   resolver logs every resolution attempt, including which path and ALC
   was used.
2. **Enable host tracing** — set `COREHOST_TRACE=1` and
   `COREHOST_TRACEFILE=corehost_verbose_tracing.log` to capture the
   runtime's own assembly-loading decisions.
3. **Review the native profiler log** — look for
   `RedirectAssemblyReferences` and `UnsafeAccessorTypeAttributeUpdater`
   entries to confirm which metadata was rewritten and which versions were
   involved.
