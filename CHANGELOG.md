# Changelog

All notable changes to this component are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.0.0/).
This component adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/compare/v1.21.0..HEAD)

### Added

### Changed

- Kafka instrumentation is updated to comply with v1.44.0 Semantic Convention
  - Renamed the `messaging.operation` attribute to `messaging.operation.name`,
  - Renamed the `messaging.client_id` attribute to `messaging.client.id`,
  - Renamed the `messaging.kafka.consumer.group` attribute to
    `messaging.consumer.group.name`,
  - Renamed the `messaging.kafka.destination.partition` attribute to
    `messaging.destination.partition.id`, whose type is `string`,
  - Renamed the `messaging.kafka.message.offset` attribute to
    `messaging.kafka.offset`,
  - Added the `messaging.operation.type` attribute,
  - Added the `error.type` attribute to failed produce and consume spans,
  - Changed the producer operation name from `publish` to `send`,
  - Changed the span name format from `{destination} {operation}` to
    `{operation} {destination}`.

#### Dependency updates

- Following packages updated
  - `Google.Protobuf` updated from `3.37.0` to `3.37.1`.

### Deprecated

### Removed

### Fixed

## [v1.21.0](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.21.0)

### Added

- Added trace context propagation support for Npgsql 11.
- Added `ILoggerProviderPlugin.CaptureLoggerProvider` for plugins.
  See [plugins documentation](./docs/plugins.md) for details.
- Support for [StackExchange.Redis](https://www.nuget.org/packages/StackExchange.Redis)
  traces instrumentation for versions `3.5.x`+ for .NET only.
- Added `meter_provider.exemplar_filter` to file-based configuration,
  defaulting to `trace_based` instead of `always_off`. Set
  `exemplar_filter: always_off` to keep the previous default behavior.

### Changed

#### Dependency updates

- Updated [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/core-1.22.0/VERSIONING.md#core-components):
  [`1.22.0`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.22.0).
- Following packages updated
  - `Google.Protobuf` updated from `3.36.2` to `3.37.0`,
  - `OpenTelemetry.Exporter.Prometheus.HttpListener`
    from `1.21.0-beta.1` to `1.22.0-beta.1`,
  - `OpenTelemetry.Instrumentation.GrpcNetClient`
    from `1.21.0-beta.1` to `1.22.0-beta.1`,
  - `OpenTelemetry.Instrumentation.Http` from `1.21.0` to `1.22.0`,
  - `OpenTelemetry.Instrumentation.Process` from `1.21.0-rc.1` to `1.22.0-rc.1`,
  - `OpenTelemetry.Instrumentation.Quartz` from `1.21.0-beta.1` to `1.22.0-beta.1`,
  - `OpenTelemetry.Instrumentation.SqlClient` from `1.21.0` to `1.22.0`,
  - `OpenTelemetry.Instrumentation.StackExchangeRedis`
    from `1.21.0-beta.1` to `1.22.0-beta.1`,
  - `OpenTelemetry.Instrumentation.Wcf` from `1.21.0-beta.1` to `1.22.0-beta.1`,
  - `OpenTelemetry.Resources.Azure` from `1.21.0-beta.1` to `1.22.0-beta.1`,
  - `OpenTelemetry.Resources.Host` from `1.21.0-beta.1` to `1.22.0-beta.1`,
  - `OpenTelemetry.Resources.OperatingSystem`
    from `1.21.0-beta.1` to `1.22.0-beta.1`,
  - `OpenTelemetry.Resources.Process` from `1.21.0-rc.1` to `1.22.0-rc.1`,
  - `OpenTelemetry.Resources.ProcessRuntime`
    from `1.21.0-beta.1` to `1.22.0-beta.1`,
  - `OpenTelemetry.Shims.OpenTracing` from `1.21.0-beta.1` to `1.22.0-beta.1`.
- .NET only, following packages updated
  - `OpenTelemetry.Instrumentation.AspNetCore` from `1.21.0` to `1.22.0`,
  - `OpenTelemetry.Instrumentation.EntityFrameworkCore`
    from `1.21.0-beta.2` to `1.22.0-beta.1`,
  - `OpenTelemetry.Resources.Container` from `1.21.0-beta.1` to `1.22.0-beta.1`.
- .NET Framework only, following packages updated
  - `Microsoft.Bcl.AsyncInterfaces` from `11.0.0` to `11.0.1`,
  - `Microsoft.Extensions.Configuration` from `11.0.0` to `11.0.1`,
  - `Microsoft.Extensions.Configuration.Abstractions` from `11.0.0` to `11.0.1`,
  - `Microsoft.Extensions.Configuration.Binder` from `11.0.0` to `11.0.1`,
  - `Microsoft.Extensions.Configuration.EnvironmentVariables`
    from `11.0.0` to `11.0.1`,
  - `Microsoft.Extensions.DependencyInjection` from `11.0.0` to `11.0.1`,
  - `Microsoft.Extensions.DependencyInjection.Abstractions`
    from `11.0.0` to `11.0.1`,
  - `Microsoft.Extensions.Diagnostics.Abstractions` from `11.0.0` to `11.0.1`,
  - `Microsoft.Extensions.Logging` from `11.0.0` to `11.0.1`,
  - `Microsoft.Extensions.Logging.Abstractions` from `11.0.0` to `11.0.1`,
  - `Microsoft.Extensions.Logging.Configuration` from `11.0.0` to `11.0.1`,
  - `Microsoft.Extensions.Options` from `11.0.0` to `11.0.1`,
  - `Microsoft.Extensions.Options.ConfigurationExtensions`
    from `11.0.0` to `11.0.1`,
  - `Microsoft.Extensions.Primitives` from `11.0.0` to `11.0.1`,
  - `OpenTelemetry.Instrumentation.AspNet` from `1.21.0` to `1.22.0`,
  - `OpenTelemetry.Instrumentation.AspNet.TelemetryHttpModule`
    from `1.21.0` to `1.22.0`,
  - `OpenTelemetry.Instrumentation.Runtime` from `1.21.0` to `1.22.0`,
  - `System.Diagnostics.DiagnosticSource` from `11.0.0` to `11.0.1`,
  - `System.IO.Pipelines` from `11.0.0` to `11.0.1`,
  - `System.Text.Encodings.Web` from `11.0.0` to `11.0.1`,
  - `System.Text.Json` from `11.0.0` to `11.0.1`.

### Removed

- Remove support for Zipkin exporter. Use OTLP exporter instead.
- Support for `StackExchange.Redis` 2.x versions below `2.13.26` and 3.x versions
  below `3.5.15` to mitigate the vulnerability described in the
  [Redis security advisory](https://github.com/seredis/StackExchange.Redis/security/advisories/GHSA-xwcw-j975-4rq6).

### Fixed

- Fix `NullReferenceException` when setting a duck-typed field or property to `null`.
  ([#5522](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/issues/5522))
- Fix a shutdown deadlock in the continuous profiler on .NET Framework.
- Preserve the capture-time interval in selective sampling batch headers when
  the interval changes before export. CPU exporters must accept format version
  `2`. Selective exporters must update their parsers and read selected samples
  through `ExportSelectedThreadSamples`.
- Export a single `log4net.rendered_message` attribute when
  `OTEL_DOTNET_AUTO_LOGS_INCLUDE_FORMATTED_MESSAGE` is `true` and a log4net
  property has the same name. The rendered message takes precedence.
- Prevent first-chance `ArgumentException` during Kafka `Consume` calls by
  starting consumer activities with the name `receive`.
- Prevent first-chance `ArgumentException` during `BasicGet` calls in
  `RabbitMQ.Client` 5.x and 6.x by starting activities with the name `receive`.

## [v1.20.0](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.20.0)

### Added

- Support for .NET 11.

### Changed

#### Dependency updates

- Updated [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/core-1.21.0/VERSIONING.md#core-components):
  [`1.21.0`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.21.0).
- Following packages updated
  - `OpenTelemetry.Exporter.Prometheus.HttpListener`
    from `1.20.1-beta.1` to `1.21.0-beta.1`,
  - `OpenTelemetry.Instrumentation.GrpcNetClient`
    from `1.20.1-beta.1` to `1.21.0-beta.1`,
  - `OpenTelemetry.Instrumentation.Http` from `1.20.2` to `1.21.0`,
  - `OpenTelemetry.Instrumentation.Process` from `1.20.1-rc.1` to `1.21.0-rc.1`,
  - `OpenTelemetry.Instrumentation.Quartz` from `1.20.1-beta.1` to `1.21.0-beta.1`,
  - `OpenTelemetry.Instrumentation.SqlClient` from `1.20.2` to `1.21.0`,
  - `OpenTelemetry.Instrumentation.StackExchangeRedis`
    from `1.20.1-beta.1` to `1.21.0-beta.1`,
  - `OpenTelemetry.Instrumentation.Wcf` from `1.20.1-beta.2` to `1.21.0-beta.1`,
  - `OpenTelemetry.OpAmp.Client` from `0.10.0-alpha.1` to `0.11.0-alpha.1`,
  - `OpenTelemetry.Shims.OpenTracing` from `1.20.1-beta.1` to `1.21.0-beta.1`,
  - `OpenTelemetry.Resources.Azure` from `1.20.2-beta.1` to `1.21.0-beta.1`,
  - `OpenTelemetry.Resources.Host` from `1.20.1-beta.1` to `1.21.0-beta.1`,
  - `OpenTelemetry.Resources.OperatingSystem`
    from `1.20.1-beta.1` to `1.21.0-beta.1`,
  - `OpenTelemetry.Resources.Process` from `1.20.1-rc.1` to `1.21.0-rc.1`,
  - `OpenTelemetry.Resources.ProcessRuntime`
    from `1.20.1-beta.1` to `1.21.0-beta.1`.
- .NET only, following packages updated
  - `OpenTelemetry.Instrumentation.AspNetCore` from `1.20.2` to `1.21.0`,
  - `OpenTelemetry.Instrumentation.EntityFrameworkCore`
    from `1.20.2-beta.1` to `1.21.0-beta.2`,
  - `OpenTelemetry.Resources.Container` from `1.20.1-beta.1` to `1.21.0-beta.1`.
- .NET 10 only, added `System.Diagnostics.DiagnosticSource` version `11.0.0`.
- .NET 11 only, following packages updated
  - `Microsoft.Extensions.Configuration` from `10.0.0` to `11.0.0`,
  - `Microsoft.Extensions.Configuration.Binder` from `10.0.0` to `11.0.0`,
  - `Microsoft.Extensions.Configuration.EnvironmentVariables`
    from `10.0.0` to `11.0.0`,
  - `Microsoft.Extensions.DependencyInjection` from `10.0.0` to `11.0.0`,
  - `Microsoft.Extensions.Logging` from `10.0.0` to `11.0.0`,
  - `Microsoft.Extensions.Logging.Configuration` from `10.0.0` to `11.0.0`,
  - `Microsoft.Extensions.Options.ConfigurationExtensions`
    from `10.0.0` to `11.0.0`.
- .NET Framework only, following packages updated
  - `Microsoft.Bcl.AsyncInterfaces` from `10.0.14` to `11.0.0`,
  - `Microsoft.Extensions.Configuration` from `10.0.14` to `11.0.0`,
  - `Microsoft.Extensions.Configuration.Abstractions`
    from `10.0.14` to `11.0.0`,
  - `Microsoft.Extensions.Configuration.Binder` from `10.0.14` to `11.0.0`,
  - `Microsoft.Extensions.Configuration.EnvironmentVariables`
    from `10.0.14` to `11.0.0`,
  - `Microsoft.Extensions.DependencyInjection` from `10.0.14` to `11.0.0`,
  - `Microsoft.Extensions.DependencyInjection.Abstractions`
    from `10.0.14` to `11.0.0`,
  - `Microsoft.Extensions.Diagnostics.Abstractions` from `10.0.14` to `11.0.0`,
  - `Microsoft.Extensions.Logging` from `10.0.14` to `11.0.0`,
  - `Microsoft.Extensions.Logging.Abstractions` from `10.0.14` to `11.0.0`,
  - `Microsoft.Extensions.Logging.Configuration` from `10.0.14` to `11.0.0`,
  - `Microsoft.Extensions.Options` from `10.0.14` to `11.0.0`,
  - `Microsoft.Extensions.Options.ConfigurationExtensions`
    from `10.0.14` to `11.0.0`,
  - `Microsoft.Extensions.Primitives` from `10.0.14` to `11.0.0`,
  - `OpenTelemetry.Instrumentation.AspNet` from `1.20.3` to `1.21.0`,
  - `OpenTelemetry.Instrumentation.AspNet.TelemetryHttpModule`
    from `1.20.3` to `1.21.0`,
  - `OpenTelemetry.Instrumentation.Runtime` from `1.20.1` to `1.21.0`,
  - `System.Diagnostics.DiagnosticSource` from `10.0.14` to `11.0.0`,
  - `System.IO.Pipelines` from `10.0.14` to `11.0.0`,
  - `System.Text.Encodings.Web` from `10.0.14` to `11.0.0`,
  - `System.Text.Json` from `10.0.14` to `11.0.0`.

### Removed

- Support for .NET 8 and .NET 9. Both frameworks reached end of support.
- Dependency on `OpenTelemetry.Instrumentation.Runtime` for .NET.

### Fixed

- Fixed `ORACLEMDA` bytecode instrumentation logging an
  `AmbiguousMatchException` on every `OracleConnection.Open` and
  `OracleConnection.OpenAsync` call, which prevented the integration from
  enabling Database OpenTelemetry Tracing on connection open.

## [v1.19.1](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.19.1)

### Changed

- macOS libraries are now built and tested against
  [macOS Sequoia 15 ARM64](https://github.com/actions/runner-images/blob/main/images/macos/macos-15-Readme.md).

#### Dependency updates

- Following packages updated
  - `OpenTelemetry.Instrumentation.Http` from `1.20.1` to `1.20.2`,
  - `OpenTelemetry.Instrumentation.SqlClient` from `1.20.1` to `1.20.2`,
  - `OpenTelemetry.Instrumentation.Wcf` from `1.20.1-beta.1` to `1.20.1-beta.2`,
  - `OpenTelemetry.OpAmp.Client` from `0.9.0-alpha.3` to `0.10.0-alpha.1`,
  - `OpenTelemetry.Resources.Azure` from `1.20.1-beta.1` to `1.20.2-beta.1`.
- .NET only, following packages updated
  - `OpenTelemetry.Instrumentation.AspNetCore` from `1.20.1` to `1.20.2`,
  - `OpenTelemetry.Instrumentation.EntityFrameworkCore`
    from `1.20.1-beta.1` to `1.20.2-beta.1`.
- .NET Framework only, following packages updated
  - `OpenTelemetry.Instrumentation.AspNet` from `1.20.2` to `1.20.3`,
  - `OpenTelemetry.Instrumentation.AspNet.TelemetryHttpModule`
    from `1.20.2` to `1.20.3`.

### Fixed

- Fixed ADO.NET bytecode instrumentation clearing `Activity.Current` after an
  async command created by a `DbDataSource`. Connection-based attributes are
  skipped when unavailable. Provider command subclasses, including Npgsql
  data-source commands, use their provider's instrumentation to avoid duplicate
  database spans.
- Fixed ADO.NET SQL sanitization for provider-specific quoting and literal
  syntax, including SQLite identifiers containing apostrophes. Improved
  redaction of account names and passwords in SQL statements.
- Limit string Kafka message keys recorded on spans to 256 characters to prevent
  oversized keys from being retained until export.

## [v1.19.0](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.19.0)

### Added

- Added bytecode instrumentation support for methods compiled with the experimental
  .NET runtime-async feature.

### Changed

#### Dependency updates

- Following packages updated
  - `OpenTelemetry.OpAmp.Client` from `0.9.0-alpha.1` to `0.9.0-alpha.3`.
- .NET Framework only, following packages updated
  - `OpenTelemetry.Instrumentation.AspNet` from `1.20.1` to `1.20.2`,
  - `OpenTelemetry.Instrumentation.AspNet.TelemetryHttpModule`
    from `1.20.1` to `1.20.2`.

### Fixed

- Fix instrumentation errors and unfinished Kafka `ProduceAsync` spans when no
  delivery result is available.
- Reject sequences and mappings supplied for scalar fields in file-based
  YAML configuration.
- Apply scalar validation to file-based trace ID sampling ratios, use `1.0` when
  the ratio is omitted or null, and reject invalid values.
- Use fallback values for empty environment variables and replace undefined
  variables without a fallback with an empty value in file-based YAML configuration.
- Prevent .NET Framework assembly redirection from hanging or reusing stale
  references when assembly-reference enumeration fails.
- Improved OpAMP plugin-state report scheduling by coalescing server-requested
  full-state reports and ensuring at least five seconds between consecutive sends.

## [v1.18.0](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.18.0)

### Added

- Added scripts to standalone distributions that prepare an on-demand
  `DOTNET_ADDITIONAL_DEPS` and `DOTNET_SHARED_STORE` assembly-conflict
  workaround from the instrumentation dependencies already included in the
  distribution. This lets framework-dependent applications make those
  dependencies available to the .NET host when automatic assembly redirection
  cannot resolve a conflict.

- Added experimental OpAMP effective configuration reporting for plugins through
  `IProvideEffectiveConfig` and `IOpAmpClient.NotifyEffectiveConfigChanged()`.
  See the
  [plugin documentation](./docs/plugins.md#effective-configuration-reporting).

- Added experimental OpAMP remote configuration status reporting for plugins through
  `IProvideRemoteConfigStatus` and `IOpAmpClient.NotifyRemoteConfigStatusChanged()`.
  Plugins can also opt into receiving remote configuration offers. See the
  [plugin documentation](./docs/plugins.md#remote-configuration-status-reporting).

### Changed

- **Breaking change:** `IContinuousProfilerExporter.ExportThreadSamples` now
  requires the CPU sampling interval for each batch as a `uint` argument in
  milliseconds.
- Reworked the experimental OpAMP plugin lifecycle with pre-start listener
  registration and manager-owned client lifetime. Only the first configured
  `IOpAmpPlugin` controls OpAMP. Hardened OpAMP startup and cleanup, including
  after plugin configuration failure. See the
  [OpAMP plugin documentation](./docs/plugins.md#opamp).

#### Dependency updates

- Updated [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/core-1.20.1/VERSIONING.md#core-components):
  [`1.20.1`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.20.1).
- Following packages updated
  - `OpenTelemetry.Exporter.Prometheus.HttpListener`
    from `1.19.1-beta.1` to `1.20.1-beta.1`,
  - `OpenTelemetry.Instrumentation.GrpcNetClient`
    from `1.19.1-beta.1` to `1.20.1-beta.1`,
  - `OpenTelemetry.Instrumentation.Http` from `1.19.0` to `1.20.1`,
  - `OpenTelemetry.Instrumentation.Process` from `1.19.0-rc.1` to `1.20.1-rc.1`,
  - `OpenTelemetry.Instrumentation.Quartz` from `1.19.0-beta.1` to `1.20.1-beta.1`,
  - `OpenTelemetry.Instrumentation.Runtime` from `1.19.0` to `1.20.1`,
  - `OpenTelemetry.Instrumentation.SqlClient` from `1.19.0` to `1.20.1`,
  - `OpenTelemetry.Instrumentation.StackExchangeRedis`
    from `1.19.0-beta.1` to `1.20.1-beta.1`,
  - `OpenTelemetry.Instrumentation.Wcf` from `1.19.1-beta.1` to `1.20.1-beta.1`,
  - `OpenTelemetry.OpAmp.Client` from `0.7.0-alpha.2` to `0.9.0-alpha.1`,
  - `OpenTelemetry.Shims.OpenTracing` from `1.19.1-beta.1` to `1.20.1-beta.1`,
  - `OpenTelemetry.Resources.Azure` from `1.19.1-beta.1` to `1.20.1-beta.1`,
  - `OpenTelemetry.Resources.Container` from `1.19.1-beta.1` to `1.20.1-beta.1`,
  - `OpenTelemetry.Resources.Host` from `1.19.1-beta.1` to `1.20.1-beta.1`,
  - `OpenTelemetry.Resources.OperatingSystem`
    from `1.19.1-beta.1` to `1.20.1-beta.1`,
  - `OpenTelemetry.Resources.Process` from `1.19.1-rc.1` to `1.20.1-rc.1`,
  - `OpenTelemetry.Resources.ProcessRuntime`
    from `1.19.1-beta.1` to `1.20.1-beta.1`.
- .NET only, following packages updated
  - `OpenTelemetry.Instrumentation.AspNetCore` from `1.19.0` to `1.20.1`,
  - `OpenTelemetry.Instrumentation.EntityFrameworkCore`
    from `1.19.0-beta.1` to `1.20.1-beta.1`.
- .NET Framework only, following packages updated
  - `Microsoft.Bcl.AsyncInterfaces` from `10.0.12` to `10.0.14`,
  - `Microsoft.Extensions.Configuration` from `10.0.12` to `10.0.14`,
  - `Microsoft.Extensions.Configuration.Abstractions` from `10.0.12` to `10.0.14`,
  - `Microsoft.Extensions.Configuration.Binder` from `10.0.12` to `10.0.14`,
  - `Microsoft.Extensions.Configuration.EnvironmentVariables`
    from `10.0.12` to `10.0.14`,
  - `Microsoft.Extensions.DependencyInjection` from `10.0.12` to `10.0.14`,
  - `Microsoft.Extensions.DependencyInjection.Abstractions`
    from `10.0.12` to `10.0.14`,
  - `Microsoft.Extensions.Diagnostics.Abstractions` from `10.0.12` to `10.0.14`,
  - `Microsoft.Extensions.Logging` from `10.0.12` to `10.0.14`,
  - `Microsoft.Extensions.Logging.Abstractions` from `10.0.12` to `10.0.14`,
  - `Microsoft.Extensions.Logging.Configuration` from `10.0.12` to `10.0.14`,
  - `Microsoft.Extensions.Options` from `10.0.12` to `10.0.14`,
  - `Microsoft.Extensions.Options.ConfigurationExtensions`
    from `10.0.12` to `10.0.14`,
  - `Microsoft.Extensions.Primitives` from `10.0.12` to `10.0.14`,
  - `OpenTelemetry.Instrumentation.AspNet` from `1.19.0` to `1.20.1`,
  - `OpenTelemetry.Instrumentation.AspNet.TelemetryHttpModule`
    from `1.19.0` to `1.20.1`,
  - `System.Diagnostics.DiagnosticSource` from `10.0.12` to `10.0.14`,
  - `System.IO.Pipelines` from `10.0.12` to `10.0.14`,
  - `System.Text.Encodings.Web` from `10.0.12` to `10.0.14`,
  - `System.Text.Json` from `10.0.12` to `10.0.14`.

### Removed

- Removed plugin configuration support for `RuntimeInstrumentationOptions`.
  These options were always a no-op and are deprecated in the
  `OpenTelemetry.Instrumentation.Runtime` package.

### Fixed

- Fix missing or incomplete SqlClient traces when `System.Data`,
  `System.Data.SqlClient`, or `Microsoft.Data.SqlClient` is already loaded at
  startup, including in .NET Framework applications hosted in IIS.
- Invalid plugin type names no longer stop automatic instrumentation or crash
  .NET Framework applications unless fail-fast is enabled.
- Auto-instrumentation messages are no longer written twice to the managed log
  file, and loader messages are no longer copied into it.
- Support native profiler assembly redirection for
  `UnsafeAccessorTypeAttribute` metadata on .NET 10 and later.

## [v1.17.0](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.17.0)

### Added

- GitHub immutable release and artifact attestation verification for the
  PowerShell installation and update commands and the shell installer. Use
  `-SkipReleaseVerification` with `Install-OpenTelemetryCore` or
  `Update-OpenTelemetryCore`, or set `SKIP_RELEASE_VERIFICATION=true` for the
  shell installer, to explicitly skip verification.
- Experimental Npgsql trace context propagation to PostgreSQL through
  `application_name`, enabled with `OTEL_DOTNET_AUTO_NPGSQL_CONTEXT_PROPAGATION`.
- Configuration for the maximum number and aggregate payload size of pending
  OpAMP custom messages.
- Support for [StackExchange.Redis](https://www.nuget.org/packages/StackExchange.Redis)
  traces instrumentation for versions `3.1.x`+ for .NET only.
- Added support for [Quartz](https://www.nuget.org/packages/Quartz)
  traces and metrics instrumentation for version `4`+ for .NET 10 only.
- `AZURECONTAINERAPPS` resource detector, detecting Azure Container Apps
  resource information for .NET only.

### Changed

- [BREAKING] The PowerShell installation and update commands and the shell
  installer now require the [GitHub CLI](https://cli.github.com/) by default.
- [BREAKING] `OpenTelemetry.OpAmp.Client` now queues outgoing messages. Its
  `Send*Async` methods were replaced by corresponding `Send*` methods. OpAMP
  plugins can call `FlushAsync` to wait until the queue is empty.
- Kafka instrumentation is updated to comply with v1.44.0 Semantic Convention
  - Renamed the `messaging.operation` attribute to `messaging.operation.name`,
  - Renamed the `messaging.client_id` attribute to `messaging.client.id`,
  - Renamed the `messaging.kafka.consumer.group` attribute to
    `messaging.consumer.group.name`,
  - Renamed the `messaging.kafka.destination.partition` attribute to
    `messaging.destination.partition.id`, whose type is `string`,
  - Renamed the `messaging.kafka.message.offset` attribute to
    `messaging.kafka.offset`,
  - Added the `messaging.operation.type` attribute,
  - Added the `error.type` attribute to failed produce and consume spans,
  - Changed the producer operation name from `publish` to `send`,
  - Changed the span name format from `{destination} {operation}` to
    `{operation} {destination}`.

#### Dependency updates

- Updated [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.19.1`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.19.1).
- Following packages updated
  - `Google.Protobuf` updated from `3.35.0` to `3.36.2`,
  - `OpenTelemetry.Exporter.Prometheus.HttpListener` from `1.18.0-beta.1` to `1.19.1-beta.1`,
  - `OpenTelemetry.Instrumentation.GrpcNetClient` from `1.16.0-beta.1` to `1.19.1-beta.1`,
  - `OpenTelemetry.Instrumentation.Http` from `1.16.0` to `1.19.0`,
  - `OpenTelemetry.Instrumentation.Process` from `1.16.0-beta.1` to `1.19.0-rc.1`,
  - `OpenTelemetry.Instrumentation.Quartz` from `1.15.1-beta.1` to `1.19.0-beta.1`,
  - `OpenTelemetry.Instrumentation.Runtime` from `1.15.1` to `1.19.0`,
  - `OpenTelemetry.Instrumentation.SqlClient` from `1.16.0` to `1.19.0`,
  - `OpenTelemetry.Instrumentation.StackExchangeRedis` from `1.16.0-beta.1` to `1.19.0-beta.1`,
  - `OpenTelemetry.Instrumentation.Wcf` from `1.16.0-beta.1` to `1.19.1-beta.1`,
  - `OpenTelemetry.OpAmp.Client` from `0.6.0-alpha.1` to `0.7.0-alpha.2`,
  - `OpenTelemetry.Shims.OpenTracing` from `1.18.0-beta.1` to `1.19.1-beta.1`,
  - `OpenTelemetry.Resources.Azure` from `1.15.1-beta.1` to `1.19.1-beta.1`,
  - `OpenTelemetry.Resources.Container` from `1.15.1-beta.1` to `1.19.1-beta.1`,
  - `OpenTelemetry.Resources.Host` from `1.15.1-beta.1` to `1.19.1-beta.1`,
  - `OpenTelemetry.Resources.OperatingSystem` from `1.15.1-beta.1` to `1.19.1-beta.1`,
  - `OpenTelemetry.Resources.Process` from `1.15.1-beta.2` to `1.19.1-rc.1`,
  - `OpenTelemetry.Resources.ProcessRuntime` from `1.15.1-beta.1` to `1.19.1-beta.1`.
- .NET only, following packages updated
  - `OpenTelemetry.Instrumentation.AspNetCore` from `1.16.0` to `1.19.0`,
  - `OpenTelemetry.Instrumentation.EntityFrameworkCore`
    from `1.16.0-beta.1` to `1.19.0-beta.1`.
- .NET Framework only, following packages updated
  - `Microsoft.Bcl.AsyncInterfaces` from `10.0.9` to `10.0.12`,
  - `Microsoft.Extensions.Configuration` from `10.0.9` to `10.0.12`,
  - `Microsoft.Extensions.Configuration.Abstractions` from `10.0.9` to `10.0.12`,
  - `Microsoft.Extensions.Configuration.Binder` from `10.0.9` to `10.0.12`,
  - `Microsoft.Extensions.Configuration.EnvironmentVariables` from `10.0.9` to `10.0.12`,
  - `Microsoft.Extensions.DependencyInjection` from `10.0.9` to `10.0.12`,
  - `Microsoft.Extensions.DependencyInjection.Abstractions`
    from `10.0.9` to `10.0.12`,
  - `Microsoft.Extensions.Diagnostics.Abstractions` from `10.0.9` to `10.0.12`,
  - `Microsoft.Extensions.Logging` from `10.0.9` to `10.0.12`,
  - `Microsoft.Extensions.Logging.Abstractions` from `10.0.9` to `10.0.12`,
  - `Microsoft.Extensions.Logging.Configuration` from `10.0.9` to `10.0.12`,
  - `Microsoft.Extensions.Options` from `10.0.9` to `10.0.12`,
  - `Microsoft.Extensions.Options.ConfigurationExtensions`
    from `10.0.9` to `10.0.12`,
  - `Microsoft.Extensions.Primitives` from `10.0.9` to `10.0.12`,
  - `OpenTelemetry.Instrumentation.AspNet` from `1.16.0` to `1.19.0`,
  - `System.Diagnostics.DiagnosticSource` from `10.0.9` to `10.0.12`,
  - `System.IO.Pipelines` from `10.0.9` to `10.0.12`,
  - `System.Text.Encodings.Web` from `10.0.9` to `10.0.12`,
  - `System.Text.Json` from `10.0.9` to `10.0.12`.

### Deprecated

- Deprecate support for [Quartz](https://www.nuget.org/packages/Quartz)
  traces instrumentation for version `3.x.x`.

### Fixed

- StackExchange.Redis trace instrumentation for asynchronous connections with
  version `3.3.0`+ for .NET only.
- Handle YAML null values consistently in file-based configuration and
  distinguish them from quoted empty strings.
- Allow an empty `opamp/development` section in file-based configuration to
  enable the OpAMP client with default settings.
- Prevent the shell installer from using a predictable path for temporary
  downloads.
- Use the standard `service.namespace` resource attribute instead of `service.namespace.name`
  when identifying an application through OpAMP.
- Fixed CallTarget bytecode instrumentation for methods declared on nested types,
  including nested types inside generic parents.

## [v1.16.0](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.16.0)

This release includes all changes from [1.16.0-beta.1](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.16.0-beta.1)
release.

### Added

- Support for `11.*` versions for following libraries:
  - `Microsoft.Data.Sqlite`,
  - `Microsoft.Extensions.Logging`,
  - `System.Data.Common`.
- Support for `SQLCLIENT` context propagation for .NET Framework
  configurable by `OTEL_DOTNET_EXPERIMENTAL_SQLCLIENT_ENABLE_TRACE_CONTEXT_PROPAGATION`
  environment variable.
- Support for OTLP exporter `gzip` compression in file-based configuration.
  Compression can also be configured through the OpenTelemetry .NET SDK
  environment variables `OTEL_EXPORTER_OTLP_COMPRESSION`,
  `OTEL_EXPORTER_OTLP_TRACES_COMPRESSION`,
  `OTEL_EXPORTER_OTLP_METRICS_COMPRESSION` and
  `OTEL_EXPORTER_OTLP_LOGS_COMPRESSION`.
- Support for Database OpenTelemetry Tracing for [Oracle.ManagedDataAccess.Core](https://www.nuget.org/packages/Oracle.ManagedDataAccess.Core)
  and [Oracle.ManagedDataAccess](https://www.nuget.org/packages/Oracle.ManagedDataAccess).

### Changed

- OpAMP default port changed from 4318 to 4320.
- [BREAKING] Plugin architecture overhaul: All plugins must now implement
  the new API (OpenTelemetry.AutoInstrumentation.PluginApi) to function.

#### Dependency updates

- Updated [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.16.0`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.16.0).
- Following packages updated
  - `Google.Protobuf` updated from `3.31.1` to `3.35.0`,
  - `OpenTelemetry.Instrumentation.GrpcNetClient` from `1.15.1-beta.1` to `1.16.0-beta.1`,
  - `OpenTelemetry.Instrumentation.Http` from `1.15.1` to `1.16.0`,
  - `OpenTelemetry.Instrumentation.Process` from `1.15.1-beta.1` to `1.16.0-beta.1`,
  - `OpenTelemetry.Instrumentation.SqlClient` from `1.15.2` to `1.16.0`,
  - `OpenTelemetry.Instrumentation.StackExchangeRedis` from `1.15.1-beta.2` to `1.16.0-beta.1`,
  - `OpenTelemetry.Instrumentation.Wcf` from `1.15.1-beta.2` to `1.16.0-beta.1`,
  - `OpenTelemetry.OpAmp.Client` from `0.3.0-alpha.1` to `0.6.0-alpha.1`.
- .NET only, following packages updated
  - `OpenTelemetry.Instrumentation.AspNetCore` from `1.15.2` to `1.16.0`,
  - `OpenTelemetry.Instrumentation.EntityFrameworkCore`
    from `1.15.1-beta.1` to `1.16.0-beta.1`.
- .NET Framework only, following packages updated
  - `Microsoft.Bcl.AsyncInterfaces` from `10.0.7` to `10.0.9`,
  - `Microsoft.Extensions.Configuration` from `10.0.7` to `10.0.9`,
  - `Microsoft.Extensions.Configuration.Abstractions` from `10.0.7` to `10.0.9`,
  - `Microsoft.Extensions.Configuration.Binder` from `10.0.7` to `10.0.9`,
  - `Microsoft.Extensions.DependencyInjection` from `10.0.7` to `10.0.9`,
  - `Microsoft.Extensions.DependencyInjection.Abstractions`
    from `10.0.7` to `10.0.9`,
  - `Microsoft.Extensions.Diagnostics.Abstractions` from `10.0.7` to `10.0.9`,
  - `Microsoft.Extensions.Logging` from `10.0.7` to `10.0.9`,
  - `Microsoft.Extensions.Logging.Abstractions` from `10.0.7` to `10.0.9`,
  - `Microsoft.Extensions.Logging.Configuration` from `10.0.7` to `10.0.9`,
  - `Microsoft.Extensions.Options` from `10.0.7` to `10.0.9`,
  - `Microsoft.Extensions.Options.ConfigurationExtensions`
    from `10.0.7` to `10.0.9`,
  - `Microsoft.Extensions.Primitives` from `10.0.7` to `10.0.9`,
  - `OpenTelemetry.Instrumentation.AspNet` from `1.15.2` to `1.16.0`,
  - `System.Diagnostics.DiagnosticSource` from `10.0.7` to `10.0.9`,
  - `System.IO.Pipelines` from `10.0.7` to `10.0.9`,
  - `System.Text.Encodings.Web` from `10.0.7` to `10.0.9`,
  - `System.Text.Json` from `10.0.7` to `10.0.9`.

### Removed

- Remove support for `OTEL_EXPERIMENTAL_CONFIG_FILE`.

### Fixed

- Suppress instrumentation while starting the OpAMP client to prevent internal
  OpAMP transport calls from being collected as traces.

## [v1.16.0-beta.1](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.16.0-beta.1)

### Added

- OpAMP extension points for plugins.
- Configuration `OTEL_DOTNET_AUTO_APP_DOMAIN_STRATEGY` added with ability to
  use:
  - `LoaderOptimizationSingleDomain` - all non-default application domains
     will be forced to load with `LoaderOptimization.SingleDomain`, preventing
     their assemblies loading as domain neutral;
  - `AssemblyRedirect` - modify app config binding redirects to load required
    assembly versions;
  - `None` - do not use any special strategy for non-default application
    domains.
  See [docs/netfx-appdomain-strategy.md](./docs/netfx-appdomain-strategy.md)
  for details.

### Changed

- Support for [StackExchange.Redis](https://www.nuget.org/packages/StackExchange.Redis)
  traces instrumentation for versions `3.x.x`+ on .NET.

#### Dependency updates

- Following packages updated
  - `OpenTelemetry.Instrumentation.StackExchangeRedis` from `1.15.0-beta.1` to `1.15.0-beta.2`,
  - `OpenTelemetry.Resources.Process` from `1.15.1-beta.1` to `1.15.1-beta.2`.

### Removed

- `instrument.sh` no longer supports launching an application when the script
  is sourced (for example, `. ./instrument.sh <command>`). To launch an
  application, execute the script directly:
  `./instrument.sh <application_executable>`.

### Fixed

- Fix dynamic configuration based attributes leak across calls.

## [v1.15.0](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.15.0)

This release include all changes from [1.15.0-beta.1](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.15.0-beta.1)
release.

### Changed

#### Dependency updates

- Updated [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.15.3`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.15.3).
- Following packages updated
  - `OpenTelemetry.Instrumentation.GrpcNetClient` from `1.15.0-beta.1` to `1.15.1-beta.1`,
  - `OpenTelemetry.Instrumentation.Http` from `1.15.0` to `1.15.1`,
  - `OpenTelemetry.Instrumentation.Process` from `1.15.0-beta.1` to `1.15.1-beta.1`,
  - `OpenTelemetry.Instrumentation.Quartz` from `1.15.0-beta.1` to `1.15.1-beta.1`,
  - `OpenTelemetry.Instrumentation.Runtime` from `1.15.0` to `1.15.1`,
  - `OpenTelemetry.Instrumentation.SqlClient` from `1.15.1` to `1.15.2`,
  - `OpenTelemetry.Instrumentation.StackExchangeRedis` from `1.15.0-beta.1` to `1.15.1-beta.1`,
  - `OpenTelemetry.Instrumentation.Wcf` from `1.15.0-beta.1` to `1.15.1-beta.2`,
  - `OpenTelemetry.Resources.Azure` from `1.15.0-beta.1` to `1.15.1-beta.1`,
  - `OpenTelemetry.Resources.Container` from `1.15.0-beta.1` to `1.15.1-beta.1`,
  - `OpenTelemetry.Resources.Host` from `1.15.0-beta.2` to `1.15.1-beta.1`,
  - `OpenTelemetry.Resources.OperatingSystem` from `1.15.0-beta.1` to `1.15.1-beta.1`,
  - `OpenTelemetry.Resources.Process` from `1.15.0-beta.1` to `1.15.1-beta.1`,
  - `OpenTelemetry.Resources.ProcessRuntime` from `1.15.0-beta.1` to `1.15.1-beta.1`.
- .NET only, following packages updated
  - `OpenTelemetry.Instrumentation.AspNetCore` from `1.15.1` to `1.15.2`,
  - `OpenTelemetry.Instrumentation.EntityFrameworkCore`
    from `1.15.0-beta.1` to `1.15.1-beta.1`.
- .NET Framework only, following packages updated
  - `Microsoft.Bcl.AsyncInterfaces` from `10.0.2` to `10.0.7`,
  - `Microsoft.Extensions.Configuration` from `10.0.2` to `10.0.7`,
  - `Microsoft.Extensions.Configuration.Abstractions` from `10.0.2` to `10.0.7`,
  - `Microsoft.Extensions.Configuration.Binder` from `10.0.2` to `10.0.7`,
  - `Microsoft.Extensions.DependencyInjection` from `10.0.2` to `10.0.7`,
  - `Microsoft.Extensions.DependencyInjection.Abstractions`
    from `10.0.2` to `10.0.7`,
  - `Microsoft.Extensions.Diagnostics.Abstractions` from `10.0.2` to `10.0.7`,
  - `Microsoft.Extensions.Logging` from `10.0.2` to `10.0.7`,
  - `Microsoft.Extensions.Logging.Abstractions` from `10.0.2` to `10.0.7`,
  - `Microsoft.Extensions.Logging.Configuration` from `10.0.2` to `10.0.7`,
  - `Microsoft.Extensions.Options` from `10.0.2` to `10.0.7`,
  - `Microsoft.Extensions.Options.ConfigurationExtensions`
    from `10.0.2` to `10.0.7`,
  - `Microsoft.Extensions.Primitives` from `10.0.2` to `10.0.7`,
  - `OpenTelemetry.Instrumentation.AspNet` from `1.15.1` to `1.15.2`,
  - `System.Diagnostics.DiagnosticSource` from `10.0.2` to `10.0.7`,
  - `System.IO.Pipelines` from `10.0.2` to `10.0.7`,
  - `System.Text.Encodings.Web` from `10.0.2` to `10.0.7`,
  - `System.Text.Json` from `10.0.2` to `10.0.7`,
  - `System.ValueTuple` from `4.6.1` to `4.6.2`.

## [v1.15.0-beta.1](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.15.0-beta.1)

### Added

- Support for [MongoDB.Driver](https://www.nuget.org/packages/MongoDB.Driver/)
  traces instrumentation for versions `3.7.0`+.
- Support for generic ADO.NET traces instrumentation.
- Support for [Microsoft.Data.Sqlite](https://www.nuget.org/packages/Microsoft.Data.Sqlite)
  `8.0.0+` traces instrumentation.
- Add support for file-based configuration file format version `1.0`.
- Add support for `OTEL_CONFIG_FILE` environment variable for file-based configuration.
  This variable takes precedence over the deprecated
  `OTEL_EXPERIMENTAL_CONFIG_FILE` environment variable.
- Configuration based instrumentation supports dynamic evaluation for
  - span names,
  - attribute values,
  - statuses.
- Add file existence validation for file-based configuration.
- Add environment variable `OTEL_DOTNET_AUTO_REDIRECT_ENABLED`
  to unify control of assembly redirection on .NET and .NET Framework.
  This variable takes precedence over the deprecated
  `OTEL_DOTNET_AUTO_NETFX_REDIRECT_ENABLED` environment variable for
  .NET Framework.

### Changed

- MongoDB instrumentation for versions `3.7.0` is updated to comply with v1.39.0
  Semantic Convention
  - Renamed the `db.system` attribute to `db.system.name`,
  - Added `db.operation.batch.size` attribute,
  - Added the `db.response.status_code` and `error.type` attributes to error spans,
  - Removed the `network.peer.address` and `network.peer.port` attributes.
- Plugins limited to one instance per type.
- Improve allocation sampling behavior at startup for
  a more even distribution of samples.
- Assembly conflict resolution strategy for .NET (See
 [docs/assembly-conflict-resolution.md](./docs/assembly-conflict-resolution.md))
  - Extend IL rewriting of assembly references for Native Profiler
    deployment on .NET,
  - Implement isolation for StartupHook-only deployment (.NET only),
  - Assembly conflict resolution strategy for .NET Framework is not changed
  - Automatically enable assembly redirection depending on deployment for .NET
    and .NET Framework. Enabled for Standalone deployment,
    and disabled for NuGet deployment.

#### Dependency updates

- Updated [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.15.2`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.15.2).
- Following packages updated
  - `OpenTelemetry.Instrumentation.SqlClient` from `1.15.0` to `1.15.1`.
- .NET only, following packages updated
  - `OpenTelemetry.Instrumentation.AspNetCore` from `1.15.0` to `1.15.1`.

### Deprecated

- `OTEL_EXPERIMENTAL_CONFIG_FILE` environment variable for file-based
  configuration is deprecated. Use `OTEL_CONFIG_FILE` instead.
- `OTEL_DOTNET_AUTO_NETFX_REDIRECT_ENABLED` environment variable to control
  assembly redirection on .NET Framework. Use
  `OTEL_DOTNET_AUTO_REDIRECT_ENABLED` instead.

### Removed

- Support of Additional Dependencies workaround for assembly conflict
  resolution via environment variables
  `DOTNET_ADDITIONAL_DEPS`/`DOTNET_SHARED_STORE`
  - These environment variables are no longer required to resolve assembly
    version conflicts for the majority of use cases. However, there is no
    operational harm in keeping them from your previous installation.
    Removing them is not yet recommended, as re-implementation of this
    workaround may be necessary for future configurations.

### Fixed

- Fix configuration based instrumentation for some .NET Framework methods.
- Fix .NET Framework assembly redirection startup by registering the loader
  before the application's entry point executes.
- When both `ENTITYFRAMEWORKCORE` and `NPGSQL` traces instrumentations are enabled,
  Entity Framework Core instrumentation now skips the
  `Npgsql.EntityFrameworkCore.PostgreSQL` provider so both instrumentations can
  stay enabled without conflicting spans.

## [1.14.1](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.14.1)

### Changed

#### Dependency updates

- Following packages updated
  - `OpenTelemetry.Instrumentation.SqlClient` from `1.15.0-rc.1` to `1.15.0`,
  - `OpenTelemetry.Resources.Host` from `1.15.0-beta.1` to `1.15.0-beta.2`.
- .NET Framework only, following packages updated
  - `OpenTelemetry.Instrumentation.AspNet` from `1.15.0` to `1.15.1`.

## [1.14.0](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.14.0)

### Added

- Add `-NoReset` switch parameter to skip service restart in PowerShell
  registration functions.
- Support for [`NLog`](https://www.nuget.org/packages/NLog/)
  logs instrumentation for versions `5.*` and `6.*` on .NET using duck typing
  for zero-config auto-injection.
- Support for file-based configuration of the IL rewrite for
  SqlClient instrumentation setting
- Add support for `StackExchange.Redis` for applications targeting .NET Framework.
- Automatically set the `service.instance.id` resource attribute if not provided.
- Support for [CoreWCF.Primitives](https://www.nuget.org/packages/CoreWCF.Primitives/)
  traces instrumentation for versions `1.8.0`+.
- Support for `temporality_preference` in file-based configuration
  for Console Metric Exporter.
- Enable ASLR, CET and CFG for native profiler libraries on Windows.
- Enable compiler flags to harden native profiler libraries on macOS and Linux.
- Support for [MongoDB.Driver](https://www.nuget.org/packages/MongoDB.Driver/)
  traces instrumentation for versions `3.5.0`+.

### Changed

- `-NoReset` parameter in `Unregister-OpenTelemetryForIIS` changed from
  `[bool]` to `[switch]`. Use `-NoReset` instead of `-NoReset $true`.
  Note: `-NoReset $true` still works, but `-NoReset $false` will not do what you
  expect. You should omit the parameter for the expected behavior.

#### Dependency updates

- Updated [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.15.0`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.15.0).
- Following packages updated
  - `OpenTelemetry.Instrumentation.GrpcNetClient` from `1.14.0-beta.1` to `1.15.0-beta.1`,
  - `OpenTelemetry.Instrumentation.Process` from `1.14.0-beta.2` to `1.15.0-beta.1`,
  - `OpenTelemetry.Instrumentation.Runtime` from `1.14.0` to `1.15.0`,
  - `OpenTelemetry.Instrumentation.Quartz` from `1.14.0-beta.2` to `1.15.0-beta.1`,
  - `OpenTelemetry.Instrumentation.SqlClient` from `1.14.0-rc.1` to `1.15.0-rc.1`,
  - `OpenTelemetry.Instrumentation.StackExchangeRedis` from `1.14.0-beta.1` to `1.15.0-beta.1`,
  - `OpenTelemetry.Instrumentation.Wcf` from `1.14.0-beta.1` to `1.15.0-beta.1`,
  - `OpenTelemetry.Resources.Azure` from `1.14.0-beta.1` to `1.15.0-beta.1`,
  - `OpenTelemetry.Resources.Container` from `1.14.0-beta.1` to `1.15.0-beta.1`,
  - `OpenTelemetry.Resources.Host` from `1.14.0-beta.1` to `1.15.0-beta.1`,
  - `OpenTelemetry.Resources.OperatingSystem` from `1.14.0-beta.1` to `1.15.0-beta.1`,
  - `OpenTelemetry.Resources.Process` from `1.14.0-beta.1` to `1.15.0-beta.1`,
  - `OpenTelemetry.Resources.ProcessRuntime` from `1.14.0-beta.1` to `1.15.0-beta.1`.
- .NET only, following packages updated
  - `OpenTelemetry.Instrumentation.AspNetCore` from `1.14.0` to `1.15.0`,
  - `OpenTelemetry.Instrumentation.EntityFrameworkCore` from `1.14.0-beta.2`
    to `1.15.0-beta.1`.
- .NET Framework only, following packages updated
  - `OpenTelemetry.Instrumentation.AspNet` from `1.14.0-rc.1` to `1.15.0`,
  - `Microsoft.Bcl.AsyncInterfaces` from `10.0.0` to `10.0.2`,
  - `Microsoft.Extensions.Configuration` from `10.0.0` to `10.0.2`,
  - `Microsoft.Extensions.Configuration.Abstractions` from `10.0.0` to `10.0.2`,
  - `Microsoft.Extensions.Configuration.Binder` from `10.0.0` to `10.0.2`,
  - `Microsoft.Extensions.DependencyInjection` from `10.0.0` to `10.0.2`,
  - `Microsoft.Extensions.DependencyInjection.Abstractions` from `10.0.0` to `10.0.2`,
  - `Microsoft.Extensions.Diagnostics.Abstractions` from `10.0.0` to `10.0.2`,
  - `Microsoft.Extensions.Logging` from `10.0.0` to `10.0.2`,
  - `Microsoft.Extensions.Logging.Abstractions` from `10.0.0` to `10.0.2`,
  - `Microsoft.Extensions.Logging.Configuration` from `10.0.0` to `10.0.2`,
  - `Microsoft.Extensions.Options` from `10.0.0` to `10.0.2`,
  - `Microsoft.Extensions.Options.ConfigurationExtensions` from `10.0.0` to `10.0.2`,
  - `Microsoft.Extensions.Primitives` from `10.0.0` to `10.0.2`,
  - `System.Diagnostics.DiagnosticSource` from `10.0.0` to `10.0.2`,
  - `System.IO.Pipelines` from `10.0.0` to `10.0.2`,
  - `System.Text.Encodings.Web` from `10.0.0` to `10.0.2`,
  - `System.Text.Json` from `10.0.0` to `10.0.2`.

### Deprecated

- Deprecate support for `OpenTracing`.
- Deprecate support for Zipkin exporter. Use OTLP exporter instead.

### Fixed

- Fixed configuration based instrumentation for generic classes and methods.

## [1.13.0](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.13.0)

This release include all changes from [1.13.0-beta.1](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.13.0-beta.1)
release.

### Added

- Support for .NET 10.
- Support for [ASP.NET Core 10 metrics](https://learn.microsoft.com/en-us/aspnet/core/log-mon/metrics/built-in?view=aspnetcore-10.0).
- Support for ASP.NET Core 10 Blazor traces from
  `Microsoft.AspNetCore.Components`
  and `Microsoft.AspNetCore.Components.Server.Circuits`.
- WCF Client support for `System.ServiceModel.Primitives` `10.0.*` on .NET 10.
- Experimental support for file-based configuration.
- Experimental support for configuration based instrumentation.
- IL rewrite for SqlCommand on .NET Framework to ensure `CommandText` is
  available for [SqlClient instrumentation](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/issues/4343).
  This is disabled by default and can be enabled via the
  `OTEL_DOTNET_AUTO_SQLCLIENT_NETFX_ILREWRITE_ENABLED` environment variable.
- Experimental support for OpAMP (by default the client is disabled).

### Changed

- Changed minimal supported version of `Microsoft.Extensions.Logging`
  for `ILOGGER` instrumentation from `9.0.0` to `8.0.0`.
- Setting `DOTNET_STARTUP_HOOKS` is now optional if the .NET CLR profiler
  is configured. If it is not set, the profiler looks for the startup hooks
  assembly and injects the configuration into the application.
- `OpenTelemetry.AutoInstrumentation.` prefixed instrumentations
  report Scope Version.

#### Dependency updates

- Updated [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.14.0`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.14.0).

- Following packages updated
  - `OpenTelemetry.Instrumentation.GrpcNetClient` from `1.12.0-beta.1` to `1.14.0-beta.1`,
  - `OpenTelemetry.Instrumentation.Http` from `1.12.0` to `1.14.0`,
  - `OpenTelemetry.Instrumentation.Process` from `1.12.0-beta.1` to `1.14.0-beta.2`,
  - `OpenTelemetry.Instrumentation.Quartz` from `1.12.0-beta.1` to `1.14.0-beta.2`,
  - `OpenTelemetry.Instrumentation.Runtime` from `1.12.0` to `1.14.0`,
  - `OpenTelemetry.Instrumentation.SqlClient` from `1.12.0-beta.2` to `1.14.0-beta.1`,
  - `OpenTelemetry.Instrumentation.Wcf` from `1.12.0-beta.1` to `1.14.0-beta.1`,
  - `OpenTelemetry.Resources.Azure` from `1.12.0-beta.1` to `1.14.0-beta.1`,
  - `OpenTelemetry.Resources.Host` from `1.12.0-beta.1` to `1.14.0-beta.1`,
  - `OpenTelemetry.Resources.OperatingSystem` from `1.12.0-beta.1` to `1.14.0-beta.1`,
  - `OpenTelemetry.Resources.Process` from `1.12.0-beta.1` to `1.14.0-beta.1`,
  - `OpenTelemetry.Resources.ProcessRuntime` from `1.12.0-beta.1` to `1.14.0-beta.1`.
- .NET only, following packages updated
  - `OpenTelemetry.Instrumentation.AspNetCore` from `1.12.0` to `1.14.0`,
  - `OpenTelemetry.Instrumentation.EntityFrameworkCore` from `1.12.0-beta.2`
    to `1.14.0-beta.2`,
  - `OpenTelemetry.Instrumentation.StackExchangeRedis` from `1.12.0-beta.2` to `1.14.0-beta.1`,
  - `OpenTelemetry.Resources.Container` from `1.12.0-beta.1` to `1.14.0-beta.1`,
  - `System.Diagnostics.DiagnosticSource` from `9.0.0` to `10.0.0`.
- .NET Framework only, following packages updated
  - `Microsoft.Bcl.AsyncInterfaces` from `9.0.8` to `10.0.0`,
  - `Microsoft.Extensions.Configuration` from `9.0.8` to `10.0.0`,
  - `Microsoft.Extensions.Configuration.Abstractions` from `9.0.8` to `10.0.0`,
  - `Microsoft.Extensions.Configuration.Binder` from `9.0.8` to `10.0.0`,
  - `Microsoft.Extensions.DependencyInjection` from `9.0.8` to `10.0.0`,
  - `Microsoft.Extensions.DependencyInjection.Abstractions` from `9.0.8` to `10.0.0`,
  - `Microsoft.Extensions.Diagnostics.Abstractions` from `9.0.8` to `10.0.0`,
  - `Microsoft.Extensions.Logging` from `9.0.8` to `10.0.0`,
  - `Microsoft.Extensions.Logging.Abstractions` from `9.0.8` to `10.0.0`,
  - `Microsoft.Extensions.Logging.Configuration` from `9.0.8` to `10.0.0`,
  - `Microsoft.Extensions.Options` from `9.0.8` to `10.0.0`,
  - `Microsoft.Extensions.Options.ConfigurationExtensions` from `9.0.8` to `10.0.0`,
  - `Microsoft.Extensions.Primitives` from `9.0.8` to `10.0.0`,
  - `OpenTelemetry.Instrumentation.AspNet` from `1.12.0-beta.1` to `1.14.0-rc.1`,
  - `System.Diagnostics.DiagnosticSource` from `9.0.8` to `10.0.0`,
  - `System.IO.Pipelines` from `9.0.8` to `10.0.0`,
  - `System.Text.Encodings.Web` from `9.0.8` to `10.0.0`,
  - `System.Text.Json` from `9.0.8` to `10.0.0`.

#### Dependencies on .NET Framework

When OpenTelemetry .NET AutoInstrumentation is compiled for .NET Framework,
it uses the `net462` Target Framework Moniker (TFM). As a result, the ZIP archive
deployment contained dependency assemblies targeted for .NET Framework 4.6.2.
Some of these assemblies were not designed to be used with later versions of
.NET Framework.

Now, when the OpenTelemetry ZIP archive is built, dependency assemblies are
included for all supported .NET Framework versions. OpenTelemetry .NET
AutoInstrumentation detects the .NET Framework version at install time
and runtime, then loads the correct version of dependency assemblies.

### Removed

- Dropped support for `OTEL_DOTNET_AUTO_SQLCLIENT_SET_DBSTATEMENT_FOR_TEXT`
  and `OTEL_DOTNET_AUTO_ENTITYFRAMEWORKCORE_SET_DBSTATEMENT_FOR_TEXT`
  These features are always enabled. Statements are sanitized.
- Support for macOS Ventura 13 x64.
  macOS libraries are built and tested against macOS Sonoma 14 arm64.

### Fixed

- Fixed deadlock occurring in Assembly Resolver.
  See [#4269](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/issues/4269)
  for details.
- Fixed rule engine check for .NET 9 to reflect longer support for [STS channel](https://devblogs.microsoft.com/dotnet/dotnet-sts-releases-supported-for-24-months/).
- Fix bug in signal specific OTLP exporter variables: `OTEL_EXPORTER_OTLP_TRACES_PROTOCOL`,
  `OTEL_EXPORTER_OTLP_METRICS_PROTOCOL` and `OTEL_EXPORTER_OTLP_LOGS_PROTOCOL`.
  See [#4593](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/issues/4593)
  for details.

## [1.13.0-beta.1](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.13.0-beta.1)

### Added

- Extend support for [RabbitMQ.Client](https://www.nuget.org/packages/RabbitMQ.Client/)
  traces instrumentation for versions `5.*`.
- Experimental support for [span-based sampling](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/issues/4227).

### Changed

#### Dependency updates

- .NET only, following packages updated
  - `OpenTelemetry.Instrumentation.StackExchangeRedis` from `1.12.0-beta.1` to `1.12.0-beta.2`.
- .NET Framework only, following packages updated
  - `Microsoft.Bcl.AsyncInterfaces` from `9.0.6` to `9.0.8`,
  - `Microsoft.Extensions.Configuration` from `9.0.6` to `9.0.8`,
  - `Microsoft.Extensions.Configuration.Abstractions` `9.0.6` to `9.0.8`,
  - `Microsoft.Extensions.Configuration.Binder` from `9.0.6` to `9.0.8`,
  - `Microsoft.Extensions.DependencyInjection` from `9.0.6` to `9.0.8`,
  - `Microsoft.Extensions.DependencyInjection.Abstractions` from `9.0.6` to `9.0.8`,
  - `Microsoft.Extensions.Diagnostics.Abstractions` from `9.0.6` to `9.0.8`,
  - `Microsoft.Extensions.Logging` from `9.0.6` to `9.0.8`,
  - `Microsoft.Extensions.Logging.Abstractions` from `9.0.6` to `9.0.8`,
  - `Microsoft.Extensions.Logging.Configuration` from `9.0.6` to `9.0.8`,
  - `Microsoft.Extensions.Options` from `9.0.6` to `9.0.8`,
  - `Microsoft.Extensions.Options.ConfigurationExtensions` from `9.0.6` to `9.0.8`,
  - `Microsoft.Extensions.Primitives` from `9.0.6` to `9.0.8`,
  - `System.Diagnostics.DiagnosticSource` from `9.0.6` to `9.0.8`,
  - `System.IO.Pipelines` from `9.0.6` to `9.0.8`,
  - `System.Text.Encodings.Web` update from `9.0.2` to `9.0.8`.
  - `System.Text.Json` update from `9.0.2` to `9.0.8`.

## [1.12.0](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.12.0)

### Added

- Support for [`Npgsql`](https://www.nuget.org/packages/Npgsql/)
  metrics instrumentation for versions `6.0.0`+ on .NET.
- In install script, Install-OpenTelemetryCore accepts optional argument RegisterAssembliesInGAC,
  which is true by default. When set to false, assemblies would not be installed
  in GAC.
- In install script, new function added: Register-AssembliesInGAC. It installs
  OpenTelemetry assemblies and dependencies in GAC.

### Changed

- Musl-based (Alpine) libraries are compiled on Alpine v3.21.
- `otel-dotnet-auto-install.sh` now optionally uses `wget` instead of `curl`,
  improving compatibility with `mcr.microsoft.com/dotnet/runtime` Alpine images.
- Non-default application domains will be forced to load with LoaderOptimization.SingleDomain

#### Dependency updates

- Updated [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.12.0`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.12.0).
- Following packages updated
  - `OpenTelemetry.Instrumentation.GrpcNetClient` from `1.11.0-beta.2` to `1.12.0-beta.1`
  - `OpenTelemetry.Instrumentation.Http` from `1.11.1` to `1.12.0`,
  - `OpenTelemetry.Instrumentation.Process` from `1.11.0-beta.2` to `1.12.0-beta.1`,
  - `OpenTelemetry.Instrumentation.Quartz` from `1.11.0-beta.2` to `1.12.0-beta.1`,
  - `OpenTelemetry.Instrumentation.Runtime` from `1.11.1` to `1.12.0`,
  - `OpenTelemetry.Instrumentation.SqlClient` from `1.11.0-beta.2` to `1.12.0-beta.2`,
  - `OpenTelemetry.Instrumentation.Wcf` from `1.11.0-beta.2` to `1.12.0-beta.1`,
  - `OpenTelemetry.Resources.Azure` from `1.11.0-beta.2` to `1.12.0-beta.1`,
  - `OpenTelemetry.Resources.Container` from `1.11.0-beta.2` to `1.12.0-beta.1`,
  - `OpenTelemetry.Resources.Host` from `1.11.0-beta.2` to `1.12.0-beta.1`,
  - `OpenTelemetry.Resources.OperatingSystem` from `1.11.0-beta.2` to `1.12.0-beta.1`,
  - `OpenTelemetry.Resources.Process` from `1.11.0-beta.2` to `1.12.0-beta.1`,
  - `OpenTelemetry.Resources.ProcessRuntime` from `1.11.0-beta.2` to `1.12.0-beta.1`.
- .NET only, following packages updated
  - `OpenTelemetry.Instrumentation.AspNetCore` from `1.11.1` to `1.12.0`,
  - `OpenTelemetry.Instrumentation.EntityFrameworkCore` from `1.11.0-beta.2`
    to `1.12.0-beta.2`,
  - `OpenTelemetry.Instrumentation.StackExchangeRedis` from `1.11.0-beta.2` to `1.12.0-beta.1`.
- .NET Framework only, following packages updated
  - `Microsoft.Bcl.AsyncInterfaces` from `9.0.2` to `9.0.6`,
  - `Microsoft.Extensions.Configuration` from `9.0.2` to `9.0.6`,
  - `Microsoft.Extensions.Configuration.Abstractions` from `9.0.2` to `9.0.6`,
  - `Microsoft.Extensions.Configuration.Binder` from `9.0.2` to `9.0.6`,
  - `Microsoft.Extensions.DependencyInjection` from `9.0.2` to `9.0.6`,
  - `Microsoft.Extensions.DependencyInjection.Abstractions` from `9.0.2` to `9.0.6`,
  - `Microsoft.Extensions.Diagnostics.Abstractions` from `9.0.2` to `9.0.6`,
  - `Microsoft.Extensions.Logging` from `9.0.2` to `9.0.6`,
  - `Microsoft.Extensions.Logging.Abstractions` from `9.0.2` to `9.0.6`,
  - `Microsoft.Extensions.Logging.Configuration` from `9.0.2` to `9.0.6`,
  - `Microsoft.Extensions.Options` from `9.0.2` to `9.0.6`,
  - `Microsoft.Extensions.Options.ConfigurationExtensions` from `9.0.2` to `9.0.6`,
  - `Microsoft.Extensions.Primitives` from `9.0.2` to `9.0.6`,
  - `OpenTelemetry.Instrumentation.AspNet` from `1.11.0-beta.2` to `1.12.0-beta.1`,
  - `System.Buffers` from `4.6.0` to `4.6.1`,
  - `System.Diagnostics.DiagnosticSource` from `9.0.2` to `9.0.6`,
  - `System.IO.Pipelines` from `9.0.2` to `9.0.6`,
  - `System.Memory` from `4.6.0` to `4.6.3`,
  - `System.Numerics.Vectors` from `4.6.0` to `4.6.1`,
  - `System.Runtime.CompilerServices.Unsafe` from `6.1.0` to `6.1.2`,
  - `System.Threading.Tasks.Extensions` update from `4.6.0` to `4.6.3`,
  - `System.Text.Json` update from `9.0.2` to `9.0.6`.
  - `System.ValueTuple` from `4.5.0` to `4.6.1`.

## [1.11.0](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.11.0)

### Changed

- Enhanced Kafka and RabbitMQ instrumentation now create spans at the start instead
  of manual start time adjustments.

#### Dependency updates

- Updated [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.11.2`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.11.2).
- Following packages updated
  - `OpenTelemetry.Instrumentation.GrpcNetClient` from `1.11.0-beta.1` to `1.11.0-beta.2`
  - `OpenTelemetry.Instrumentation.Http` from `1.11.0` to `1.11.1`,
  - `OpenTelemetry.Instrumentation.Process` from `1.11.0-beta.1` to `1.11.0-beta.2`,
  - `OpenTelemetry.Instrumentation.Quartz` from `1.11.0-beta.1` to `1.11.0-beta.2`,
  - `OpenTelemetry.Instrumentation.Runtime` from `1.11.0` to `1.11.1`,
  - `OpenTelemetry.Instrumentation.SqlClient` from `1.11.0-beta.1` to `1.11.0-beta.2`,
  - `OpenTelemetry.Instrumentation.Wcf` from `1.11.0-beta.1` to `1.11.0-beta.2`,
  - `OpenTelemetry.Resources.Azure` from `1.11.0-beta.1` to `1.11.0-beta.2`,
  - `OpenTelemetry.Resources.Container` from `1.11.0-beta.1` to `1.11.0-beta.2`,
  - `OpenTelemetry.Resources.Host` from `1.11.0-beta.1` to `1.11.0-beta.2`,
  - `OpenTelemetry.Resources.OperatingSystem` from `1.11.0-beta.1` to `1.11.0-beta.2`,
  - `OpenTelemetry.Resources.Process` from `1.11.0-beta.1` to `1.11.0-beta.2`,
  - `OpenTelemetry.Resources.ProcessRuntime` from `1.11.0-beta.1` to `1.11.0-beta.2`.
- .NET only, following packages updated
  - `OpenTelemetry.Instrumentation.AspNetCore` from `1.11.0` to `1.11.1`,
  - `OpenTelemetry.Instrumentation.EntityFrameworkCore` from `1.11.0-beta.1`
    to `1.11.0-beta.2`,
  - `OpenTelemetry.Instrumentation.StackExchangeRedis` from `1.11.0-beta.1` to `1.11.0-beta.2`.
- .NET Framework only, following packages updated
  - `Microsoft.Bcl.AsyncInterfaces` updated from `9.0.1` to `9.0.2`,
  - `Microsoft.Extensions.Configuration` updated from `9.0.1` to `9.0.2`,
  - `Microsoft.Extensions.Configuration.Abstractions` updated from `9.0.1` to `9.0.2`,
  - `Microsoft.Extensions.Configuration.Binder` updated from `9.0.1` to `9.0.2`,
  - `Microsoft.Extensions.DependencyInjection` updated from `9.0.1` to `9.0.2`,
  - `Microsoft.Extensions.DependencyInjection.Abstractions`
    updated from `9.0.1` to `9.0.2`,
  - `Microsoft.Extensions.Diagnostics.Abstractions` updated from `9.0.1` to `9.0.2`,
  - `Microsoft.Extensions.Logging` updated from `9.0.1` to `9.0.2`,
  - `Microsoft.Extensions.Logging.Abstractions` updated from `9.0.1` to `9.0.2`,
  - `Microsoft.Extensions.Logging.Configuration` updated from `9.0.1` to `9.0.2`,
  - `Microsoft.Extensions.Options` updated from `9.0.1` to `9.0.2`,
  - `Microsoft.Extensions.Options.ConfigurationExtensions`
    updated from `9.0.1` to `9.0.2`,
  - `Microsoft.Extensions.Primitives` updated from `9.0.1` to `9.0.2`,
  - `OpenTelemetry.Instrumentation.AspNet` from `1.11.0-beta.1` to `1.11.0-beta.2`,
  - `System.Diagnostics.DiagnosticSource` updated from `9.0.1` to `9.0.2`,
  - `System.IO.Pipelines` updated from `9.0.1` to `9.0.2`,
  - `System.Text.Encodings.Web` update from `9.0.1` to `9.0.2`,
  - `System.Text.Json` update from `9.0.1` to `9.0.2`.

### Fixed

- Fixed [DoS Vulnerability in TraceContextPropagator.Extract](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/security/advisories/GHSA-vc29-vg52-6643).

## [1.10.0](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.10.0)

This release include all changes from [1.10.0-beta.1](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.10.0-beta.1)
release.

### Changed

#### Dependency updates

- Updated [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.11.1`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.11.1).
- Following packages updated
  - `OpenTelemetry.Instrumentation.GrpcNetClient` from `1.10.0-beta.1` to `1.11.0-beta.1`
  - `OpenTelemetry.Instrumentation.Http` from `1.10.0` to `1.11.0`,
  - `OpenTelemetry.Instrumentation.Process` from `1.10.0-beta.1` to `1.11.0-beta.1`,
  - `OpenTelemetry.Instrumentation.Quartz` from `1.10.0-beta.1` to `1.11.0-beta.1`,
  - `OpenTelemetry.Instrumentation.Runtime` from `1.10.0` to `1.11.0`,
  - `OpenTelemetry.Instrumentation.SqlClient` from `1.10.0-beta.1` to `1.11.0-beta.1`,
  - `OpenTelemetry.Instrumentation.Wcf` from `1.10.0-beta.1` to `1.11.0-beta.1`,
  - `OpenTelemetry.Resources.Azure` from `1.10.0-beta.1` to `1.11.0-beta.1`,
  - `OpenTelemetry.Resources.Container` from `1.10.0-beta.1` to `1.11.0-beta.1`,
  - `OpenTelemetry.Resources.Host` from `1.10.0-beta.1` to `1.11.0-beta.1`,
  - `OpenTelemetry.Resources.OperatingSystem` from `1.10.0-beta.1` to `1.11.0-beta.1`,
  - `OpenTelemetry.Resources.Process` from `1.10.0-beta.1` to `1.11.0-beta.1`,
  - `OpenTelemetry.Resources.ProcessRuntime` from `1.10.0-beta.1` to `1.11.0-beta.1`.
- .NET only, following packages updated
  - `OpenTelemetry.Instrumentation.AspNetCore` from `1.10.1` to `1.11.0`,
  - `OpenTelemetry.Instrumentation.EntityFrameworkCore` from `1.10.0-beta.1`
    to `1.11.0-beta.1`,
  - `OpenTelemetry.Instrumentation.StackExchangeRedis` from `1.10.0-beta.1` to `1.11.0-beta.1`.
- .NET Framework only, following packages updated
  - `Microsoft.Bcl.AsyncInterfaces` updated from `9.0.0` to `9.0.1`,
  - `Microsoft.Extensions.Configuration` updated from `9.0.0` to `9.0.1`,
  - `Microsoft.Extensions.Configuration.Abstractions` updated from `9.0.0` to `9.0.1`,
  - `Microsoft.Extensions.Configuration.Binder` updated from `9.0.0` to `9.0.1`,
  - `Microsoft.Extensions.DependencyInjection` updated from `9.0.0` to `9.0.1`,
  - `Microsoft.Extensions.DependencyInjection.Abstractions`
    updated from `9.0.0` to `9.0.1`,
  - `Microsoft.Extensions.Diagnostics.Abstractions` updated from `9.0.0` to `9.0.1`,
  - `Microsoft.Extensions.Logging` updated from `9.0.0` to `9.0.1`,
  - `Microsoft.Extensions.Logging.Abstractions` updated from `9.0.0` to `9.0.1`,
  - `Microsoft.Extensions.Logging.Configuration` updated from `9.0.0` to `9.0.1`,
  - `Microsoft.Extensions.Options` updated from `9.0.0` to `9.0.1`,
  - `Microsoft.Extensions.Options.ConfigurationExtensions`
    updated from `9.0.0` to `9.0.1`,
  - `Microsoft.Extensions.Primitives` updated from `9.0.0` to `9.0.1`,
  - `OpenTelemetry.Instrumentation.AspNet` from `1.10.0-beta.1` to `1.11.0-beta.1`,
  - `System.IO.Pipelines` updated from `9.0.0` to `9.0.1`,
  - `System.Diagnostics.DiagnosticSource` updated from `9.0.0` to `9.0.1`,
  - `System.Text.Encodings.Web` update from `9.0.0` to `9.0.1`,
  - `System.Text.Json` update from `9.0.0` to `9.0.1`,
  - `System.Threading.Tasks.Extensions"` update from `4.5.4` to `4.6.0`.

### Removed

#### Dependency removals

- Following packages removed
  - `Google.Protobuf`.
- .NET only, following packages removed
  - `Grpc.Core.Api`.
  - `Grpc.Net.Client`.
  - `Grpc.Net.Common.dll`.

### Fixed

## [1.10.0-beta.1](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.10.0-beta.1)

### Added

- Support for .NET9.
- Support for [RabbitMQ.Client](https://www.nuget.org/packages/RabbitMQ.Client/)
  traces instrumentation for versions `7.0.0`+.
- [log4net](https://www.nuget.org/packages/log4net/) [OpenTelemetry appender](https://opentelemetry.io/docs/concepts/signals/logs/#log-appender--bridge)
  for versions >= `2.0.13` && < `4.0.0`
- [log4net](https://www.nuget.org/packages/log4net/) trace context injection
 for versions >= `2.0.13` && < `4.0.0`.
- Support for SqlClient metrics.

### Changed

- Kafka and RabbitMQ 6 tags `otel.status_code` and `otel.status_description` are
  replaced by native fields `Status` and `StatusDescription`.
- Changed minimal supported version of `Microsoft.Extensions.Logging`
  for `ILOGGER` instrumentation from `8.0.0` to `9.0.0`.
- Glibc native libraries are compiled on Ubuntu v16.04.
- Changed `MongoDB` traces instrumentation to the bytecode version. It supports
  `MongoDB.Driver.Core` from `2.7.0` and `MongoDB.Driver` from `3.0.0`.

#### Dependency updates

- Updated [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.10.0`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.10.0).
- Following packages updated
  - `Microsoft.Extensions.Configuration.Binder` from `8.0.2` to `9.0.0`,
  - `Microsoft.Extensions.Logging.Configuration` from `8.0.0` to `9.0.0`,
  - `OpenTelemetry.Exporter.Prometheus.HttpListener` from `1.9.0-beta.2` to `1.10.0-beta.1`,
  - `OpenTelemetry.Instrumentation.GrpcNetClient` from `1.9.0-beta.1` to `1.10.0-beta.1`
  - `OpenTelemetry.Instrumentation.Http` from `1.9.0` to `1.10.0`,
  - `OpenTelemetry.Instrumentation.Process` from `0.5.0-beta.7` to `1.10.0-beta.1`,
  - `OpenTelemetry.Instrumentation.Quartz` from `1.0.0-beta.3` to `1.10.0-beta.1`,
  - `OpenTelemetry.Instrumentation.Runtime` from `1.9.0` to `1.10.0`,
  - `OpenTelemetry.Instrumentation.SqlClient` from `1.9.0-beta.1` to `1.10.0-beta.1`,
  - `OpenTelemetry.Instrumentation.Wcf` from `1.0.0-rc.18` to `1.10.0-beta.1`,
  - `OpenTelemetry.Resources.Azure` from `1.0.0-beta.9` to `1.10.0-beta.1`,
  - `OpenTelemetry.Resources.Container` from `1.0.0-beta.9` to `1.10.0-beta.1`,
  - `OpenTelemetry.Resources.Host` from `0.1.0-beta.3` to `1.10.0-beta.1`,
  - `OpenTelemetry.Resources.OperatingSystem` from `0.1.0-alpha.4` to `1.10.0-beta.1`,
  - `OpenTelemetry.Resources.Process` from `0.1.0-beta.3` to `1.10.0-beta.1`,
  - `OpenTelemetry.Resources.ProcessRuntime` from `0.1.0-beta.2` to `1.10.0-beta.1`.
- .NET only, following packages updated
  - `OpenTelemetry.Instrumentation.AspNetCore` from `1.9.0` to `1.10.1`,
  - `OpenTelemetry.Instrumentation.EntityFrameworkCore` from `1.0.0-beta.12`
    to `1.10.0-beta.1`,
  - `OpenTelemetry.Instrumentation.StackExchangeRedis` from `1.9.0-beta.1` to `1.10.0-beta.1`,
  - `System.Diagnostics.DiagnosticSource` from `8.0.0` to `9.0.0`.
- .NET Framework only, following packages updated
  - `Google.Protobuf` updated from `3.28.3` to `3.29.1`,
  - `Microsoft.Bcl.AsyncInterfaces` from `8.0.0` to `9.0.0`,
  - `Microsoft.Extensions.Configuration` from `9.0.0` to `9.0.0`,
  - `Microsoft.Extensions.Configuration.Abstractions` from `8.0.0` to `9.0.0`,
  - `Microsoft.Extensions.DependencyInjection` from `8.0.1` to `9.0.0`,
  - `Microsoft.Extensions.DependencyInjection.Abstractions` from `8.0.2` to `9.0.0`,
  - `Microsoft.Extensions.Logging` from `8.0.0` to `9.0.0`,
  - `Microsoft.Extensions.Logging.Abstractions` from `8.0.1` to `9.0.0`,
  - `Microsoft.Extensions.Options` from `8.0.2` to `9.0.0`,
  - `Microsoft.Extensions.Options.ConfigurationExtensions` from `8.0.0` to `9.0.0`,
  - `Microsoft.Extensions.Primitives` from `8.0.0` to `9.0.0`,
  - `OpenTelemetry.Instrumentation.AspNet` from `1.9.0-beta.1` to `1.10.0-beta.1`,
  - `System.Buffers` from `4.5.5` to `4.6.0`,
  - `System.Memory` from `4.5.5` to `4.6.0`,
  - `System.Numerics.Vectors` from `4.5.0` to `4.6.0`,
  - `System.Diagnostics.DiagnosticSource` from `8.0.1` to `9.0.0`,
  - `System.Runtime.CompilerServices.Unsafe` from `6.0.0` to `6.1.0`,
  - `System.Text.Encodings.Web` from `8.0.0` to `9.0.0`,
  - `System.Text.Json` from `8.0.5` to `9.0.0`.

### Removed

- Support for .NET 6 and .NET 7. Both framework reached end of support.
- Support for macOS Monterey 12 x64.
  macOs libraries are built and tested against macOS Ventura 13 x64.
- `MongoDB.Driver.Core.Extensions.DiagnosticSources` dependency is removed.

## [1.9.0](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.9.0)

### Changed

- Musl-based (Alpine) libraries are compiled on Alpine v3.20.

#### Dependency updates

- Following packages updated
  - `OpenTelemetry.Instrumentation.Wcf` from `1.0.0-rc.17` to `1.0.0-rc.18`,
- .NET Framework only, following packages updated
  - `Google.Protobuf` updated from `3.28.2` to `3.28.3`,
  - `Grpc.Core.Api` from `2.66.0` to `2.67.0`,
  - `Microsoft.Extensions.DependencyInjection` from `8.0.0` to `8.0.1`,
  - `Microsoft.Extensions.DependencyInjection.Abstractions` from `8.0.1` to `8.0.2`,
  - `System.Diagnostics.DiagnosticSource` from `8.0.0` to `8.0.1`,
  - `System.Text.Json` from `8.0.4` to `8.0.5`.

### Deprecated

- Support for macOS Monterey 12 x64.
  All further releases will be supporting macOS Ventura 13 x64
  and newer.

### Removed

- Drop support for following environment variables:
  `OTEL_DOTNET_AUTO_TRACES_CONSOLE_EXPORTER_ENABLED`,
  `OTEL_DOTNET_AUTO_METRICS_CONSOLE_EXPORTER_ENABLED`, and
  `OTEL_DOTNET_AUTO_LOGS_CONSOLE_EXPORTER_ENABLED`.
  Instead, use `console` as one of the values for the following environment variables:
  `OTEL_TRACES_EXPORTER`
  `OTEL_METRICS_EXPORTER`
  `OTEL_LOGS_EXPORTER`.

## [1.8.0](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.8.0)

### Added

- Support for Operating System resource detector.
- Support for [RabbitMQ.Client](https://www.nuget.org/packages/RabbitMQ.Client/)
  traces instrumentation for versions `6.0.0`-`6.*.*`
- Support for NServiceBus 9.1+ metrics instrumentations.
- Added support for OTEL_TRACES_EXPORTER, OTEL_METRICS_EXPORTER, OTEL_LOGS_EXPORTER
  to handle comma-separated list.
- The environment variables `OTEL_TRACES_EXPORTER`, `OTEL_METRICS_EXPORTER`,
  and `OTEL_LOGS_EXPORTER` now support configuring console exporters for traces,
  metrics, and logs, respectively.
- Support signal specific OTLP exporter variables (See [docs](./docs/config.md#otlp)):
  - `OTEL_EXPORTER_OTLP_TRACES_ENDPOINT`,
  - `OTEL_EXPORTER_OTLP_TRACES_HEADERS`,
  - `OTEL_EXPORTER_OTLP_TRACES_TIMEOUT`,
  - `OTEL_EXPORTER_OTLP_TRACES_PROTOCOL`,
  - `OTEL_EXPORTER_OTLP_METRICS_ENDPOINT`,
  - `OTEL_EXPORTER_OTLP_METRICS_HEADERS`,
  - `OTEL_EXPORTER_OTLP_METRICS_TIMEOUT`,
  - `OTEL_EXPORTER_OTLP_METRICS_PROTOCOL`,
  - `OTEL_EXPORTER_OTLP_LOGS_ENDPOINT`,
  - `OTEL_EXPORTER_OTLP_LOGS_HEADERS`,
  - `OTEL_EXPORTER_OTLP_LOGS_TIMEOUT`,
  - `OTEL_EXPORTER_OTLP_LOGS_PROTOCOL`.
- Support for air-gapped installations through `DOWNLOAD_DIR` or `LOCAL_PATH`
  arguments to `otel-dotnet-auto-install.sh`.
- Added `OTEL_DOTNET_AUTO_LOGGER` to select preferred sink for AutoInstrumentation
  diagnostic logs.
- Issue a warning before publish if auto-instrumentation NuGet
  package is referenced and runtime identifier is not specified.

### Changed

- More restrictive handling of invalid values in comma-separated lists.
  When invalid value is recognized (unsupported option, supported option
  with leading or trailing whitespaces, empty value, duplicate)
  warning is logged, and if `FailFast` is enabled, exception is thrown.
- Referencing `OpenTelemetry.AutoInstrumentation` manually no longer visibly injects
  instrumentation scripts into projects in an editor's solution window.

#### Dependency updates

- Following packages updated
  - `MongoDB.Driver.Core.Extensions.DiagnosticSources` from `1.4.0` to `1.5.0`,
  - `OpenTelemetry.Exporter.Prometheus.HttpListener` from `1.9.0-beta.1` to `1.9.0-beta.2`,
  - `OpenTelemetry.Instrumentation.Process` from `0.5.0-beta.6` to `0.5.0-beta.7`,
  - `OpenTelemetry.Resources.Azure` from `1.0.0-beta.8` to `1.0.0-beta.9`,
  - `OpenTelemetry.Resources.Host` from `0.1.0-beta.2` to `0.1.0-beta.3`,
  - `OpenTelemetry.Resources.Process` from `0.1.0-beta.2` to `0.1.0-beta.3`,
  - `OpenTelemetry.Shims.OpenTracing` from `1.9.0-beta.1` to `1.9.0-beta.2`.
- .NET only, following packages updated
  - `OpenTelemetry.Instrumentation.StackExchangeRedis` from `1.0.0-rc9.15` to `1.9.0-beta.1`.
- .NET Framework only, following packages updated
  - `Google.Protobuf` updated from `3.27.1` to `3.28.2`,
  - `Grpc.Core.Api` from `2.63.0` to `2.66.0`,
  - `Microsoft.Extensions.Configuration.Binder` from `8.0.1` to `8.0.2`,
  - `System.Text.Json` from `8.0.3` to `8.0.4`.

### Deprecated

- Environment variables `OTEL_DOTNET_AUTO_TRACES_CONSOLE_EXPORTER_ENABLED`,
  `OTEL_DOTNET_AUTO_METRICS_CONSOLE_EXPORTER_ENABLED`, and
  `OTEL_DOTNET_AUTO_LOGS_CONSOLE_EXPORTER_ENABLED` are now marked as deprecated.

### Removed

- Support for macOS Big Sur 11 x64.
  macOs libraries are built and tested against macOS Monterey 12 x64.
- Support for `MongoDB.Driver.Core` < 2.28.0.
- Support for `StackExchange.Redis` < 2.6.122.

### Fixed

- Initialize WCF instrumentation only when necessary ([#3650](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/pull/3650))

## [1.7.0](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.7.0)

- [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.9.0`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.9.0)
- `System.Diagnostics.DiagnosticSource`: [`8.0.0`](https://www.nuget.org/packages/System.Diagnostics.DiagnosticSource/8.0.0)

### Added

- Support for capturing HTTP headers for following traces instrumentations:
  - ASP.NET, configurable by
    `OTEL_DOTNET_AUTO_TRACES_ASPNET_INSTRUMENTATION_CAPTURE_REQUEST_HEADERS`
    and `OTEL_DOTNET_AUTO_TRACES_ASPNET_INSTRUMENTATION_CAPTURE_RESPONSE_HEADERS`,
  - ASP.NET Core, configurable by
    `OTEL_DOTNET_AUTO_TRACES_ASPNETCORE_INSTRUMENTATION_CAPTURE_REQUEST_HEADERS`
    and `OTEL_DOTNET_AUTO_TRACES_ASPNETCORE_INSTRUMENTATION_CAPTURE_RESPONSE_HEADERS`,
  - HTTP Client, configurable by
    `OTEL_DOTNET_AUTO_TRACES_HTTP_INSTRUMENTATION_CAPTURE_REQUEST_HEADERS`
    and `OTEL_DOTNET_AUTO_TRACES_HTTP_INSTRUMENTATION_CAPTURE_RESPONSE_HEADERS`.
- Support for capturing gRPC metadata for Grpc.Net.Client traces instrumentation.
  It can by configured by
  `OTEL_DOTNET_AUTO_TRACES_GRPCNETCLIENT_INSTRUMENTATION_CAPTURE_REQUEST_METADATA`
  and `OTEL_DOTNET_AUTO_TRACES_GRPCNETCLIENT_INSTRUMENTATION_CAPTURE_RESPONSE_METADATA`.
- Support for [Oracle.ManagedDataAccess.Core](https://www.nuget.org/packages/Oracle.ManagedDataAccess.Core)
  and [Oracle.ManagedDataAccess](https://www.nuget.org/packages/Oracle.ManagedDataAccess)
  traces instrumentation from 23.4.0 together with support for
  `OTEL_DOTNET_AUTO_ORACLEMDA_SET_DBSTATEMENT_FOR_TEXT` environment variable.
  ARM64 platform is not supported.
- Add support for NServiceBus 9.x metrics and traces instrumentations.

### Changed

- Musl-based (Alpine) libraries are compiled on Alpine v3.19.
- Do not use message creation context as a parent for consumer spans for `Confluent.Kafka`
  client instrumentation. See the [issue](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/issues/3434)
  for details.
- Do not create consumer spans related to `PartitionEOF` events
  for `Confluent.Kafka` client instrumentation.
- Following properties can be set before calling plugins:
  - `OpenTelemetry.Instrumentation.AspNetCore.AspNetCoreTraceInstrumentationOptions.EnrichWithHttpRequest`,
  - `OpenTelemetry.Instrumentation.AspNetCore.AspNetCoreTraceInstrumentationOptions.EnrichWithHttpResponse`,
  - `OpenTelemetry.Instrumentation.AspNet.AspNetTraceInstrumentationOptions.EnrichWithHttpRequest`,
  - `OpenTelemetry.Instrumentation.AspNet.AspNetTraceInstrumentationOptions.EnrichWithHttpResponse`,
  - `OpenTelemetry.Instrumentation.GrpcNetClient.GrpcClientTraceInstrumentationOptions.EnrichWithHttpRequestMessage`,
  - `OpenTelemetry.Instrumentation.GrpcNetClient.GrpcClientTraceInstrumentationOptions.EnrichWithHttpResponseMessage`,
  - `OpenTelemetry.Instrumentation.Http.HttpClientTraceInstrumentationOptions.EnrichWithHttpRequestMessage`,
  - `OpenTelemetry.Instrumentation.Http.HttpClientTraceInstrumentationOptions.EnrichWithHttpWebRequest`,
  - `OpenTelemetry.Instrumentation.Http.HttpClientTraceInstrumentationOptions.EnrichWithHttpResponseMessage`,
  - `OpenTelemetry.Instrumentation.Http.HttpClientTraceInstrumentationOptions.EnrichWithHttpWebResponse`.

#### Dependency updates

- Updated [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.9.0`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.9.0).
- Following packages updated
  - `OpenTelemetry.Exporter.Prometheus.HttpListener` from `1.8.0-rc.1` to `1.9.0-beta.1`,
  - `OpenTelemetry.Instrumentation.GrpcNetClient` from `1.8.0-beta.1` to `1.9.0-beta.1`,
  - `OpenTelemetry.Instrumentation.Http` from `1.8.1` to `1.9.0`,
  - `OpenTelemetry.Instrumentation.Process` from `0.5.0-beta.5` to `0.5.0-beta.6`,
  - `OpenTelemetry.Instrumentation.Quartz` from `1.0.0-beta.2` to `1.0.0-beta.3`,
  - `OpenTelemetry.Instrumentation.Runtime` from `1.8.0` to `1.9.0`,
  - `OpenTelemetry.Instrumentation.SqlClient` from `1.8.0-beta.1` to `1.9.0-beta.1`,
  - `OpenTelemetry.Instrumentation.StackExchangeRedis` from `1.0.0-rc9.14` to `1.0.0-rc9.15`,
  - `OpenTelemetry.Instrumentation.Wcf` from `1.0.0-rc.16` to `1.0.0-rc.17`,
  - `OpenTelemetry.Shims.OpenTracing` from `1.7.0-beta.1` to `1.9.0-beta.1`,
  - `OpenTelemetry.Resources.Azure` from `1.0.0-beta.7` to `1.0.0-beta.8`,
  - `OpenTelemetry.Resources.Host` from `0.1.0-beta.1` to `0.1.0-beta.2`.
  - `OpenTelemetry.Resources.Process` from `0.1.0-beta.1` to `0.1.0-beta.2`.
  - `OpenTelemetry.Resources.ProcessRuntime` from `0.1.0-beta.1` to `0.1.0-beta.2`.
- .NET only, following packages updated
  - `OpenTelemetry.Instrumentation.AspNetCore` from `1.8.1` to `1.9.0`,
  - `OpenTelemetry.Instrumentation.EntityFrameworkCore` from `1.0.0-beta.11`
    to `1.0.0-beta.12`,
  - `OpenTelemetry.Resources.Container` from `1.0.0-beta.7` to `1.0.0-beta.9`.
- .NET Framework only, following packages updated
  - `OpenTelemetry.Instrumentation.AspNet` from `1.8.0-beta.2` to `1.9.0-beta.1`.

### Deprecated

- Support for macOS Big Sur 11 x64.
  All further releases will be supporting macOS Monterey 12 x64
  and newer.

## [1.6.0](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.6.0)

- [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.8.1`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.8.1)
- `System.Diagnostics.DiagnosticSource`: [`8.0.0`](https://www.nuget.org/packages/System.Diagnostics.DiagnosticSource/8.0.0)

### Changed

- To prevent sensitive information from leaking through query strings, the
  following instrumentations redact by default any value detected in query string
  components when building the `url.query` or the `url.full` attributes:
  `OpenTelemetry.Instrumentation.Http`, `OpenTelemetry.Instrumentation.AspNetCore`,
  `OpenTelemetry.Instrumentation.AspNet`. For example, `?key1=value1&key2=value2`
  becomes `?key1=Redacted&key2=Redacted`. You can customize this behavior through
  the environment variables. See the
  [instrumentation options](./docs/config.md#instrumentation-options) table for
  details.

#### Dependency updates

- Following packages updated
  - `OpenTelemetry.Instrumentation.Http` from `1.8.0` to `1.8.1`.
- Following packages replaced
  - `OpenTelemetry.ResourceDetectors.Azure` version `1.0.0-beta.6`
    by `OpenTelemetry.Resources.Azure` version `1.0.0-beta.7`,
  - `OpenTelemetry.ResourceDetectors.Host` version `0.1.0-alpha.3`
    by `OpenTelemetry.Resources.Host` version `0.1.0-beta.1`,
  - `OpenTelemetry.ResourceDetectors.Process` version `0.1.0-alpha.3`
    by `OpenTelemetry.Resources.Process` version `0.1.0-beta.1`,
  - `OpenTelemetry.ResourceDetectors.ProcessRuntime` version `0.1.0-alpha.3`
    by `OpenTelemetry.Resources.ProcessRuntime` version `0.1.0-beta.1`.
- .NET only, following packages updated
  - `Microsoft.Extensions.Configuration.Binder` from `8.0.0` to `8.0.1`,
  - `OpenTelemetry.Instrumentation.AspNetCore` from `1.8.0` to `1.8.1`.
- .NET only, following packages replaced:
  - `OpenTelemetry.ResourceDetectors.Container` version `1.0.0-beta.7`
    by `OpenTelemetry.Resources.Container` version `1.0.0-beta.8`.
- .NET Framework only, following packages updated
  - `Grpc.Core.Api` from `2.62.0` to `2.63.0`,
  - `OpenTelemetry.Instrumentation.AspNet` from `1.8.0-beta.1` to `1.8.0-beta.2`.

### Fixed

- Stop creating `receive` consumer spans for consume attempts that returned no message.
  For details, see [#3367](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/issues/3367)

## [1.5.0](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.5.0)

- Updated [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.8.1`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.8.1).
- [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.8.0`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.8.0)
- `System.Diagnostics.DiagnosticSource`: [`8.0.0`](https://www.nuget.org/packages/System.Diagnostics.DiagnosticSource/8.0.0)

### Added

- .NET only, warning in logs about End of Support date
  and upcoming End of Support date for .NET version.
- Experimental support for ARM64 on Ubuntu, Alpine and Debian based images.
- Experimental ARM64 support for the `OpenTelemetry.AutoInstrumentation` NuGet package.

### Changed

- Changed supported method parameters for plugins
  - from `OpenTelemetry.Instrumentation.AspNet.AspNetInstrumentationOptions`
    to `OpenTelemetry.Instrumentation.AspNet.AspNetTraceInstrumentationOptions`.

#### Dependency updates

- Updated [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.8.0`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.8.0).
- Following packages updated
  - `MongoDB.Driver.Core.Extensions.DiagnosticSources` from `1.3.0` to `1.4.0`.
  - `OpenTelemetry.Exporter.Prometheus.HttpListener` from `1.7.0-rc.1` to `1.8.0-rc.1`,
  - `OpenTelemetry.Instrumentation.Http` from `1.7.1` to `1.8.0`,
  - `OpenTelemetry.Instrumentation.Process` from `0.5.0-beta.4` to `0.5.0-beta.5`,
  - `OpenTelemetry.Instrumentation.Quartz` from `1.0.0-beta.1` to `1.0.0-beta.2`,
  - `OpenTelemetry.Instrumentation.Runtime` from `1.7.0` to `1.8.0`,
  - `OpenTelemetry.Instrumentation.SqlClient` from `1.7.0-beta.1` to `1.8.0-beta.1`,
  - `OpenTelemetry.Instrumentation.StackExchangeRedis` from `1.0.0-rc9.13` to `1.0.0-rc9.14`,
  - `OpenTelemetry.Instrumentation.Wcf` from `1.0.0-rc.15` to `1.0.0-rc.16`,
  - `OpenTelemetry.ResourceDetectors.Azure` from `1.0.0-beta.5` to `1.0.0-beta.6`,
  - `OpenTelemetry.ResourceDetectors.Host` from `0.1.0-alpha.2` to `0.1.0-alpha.3`.
  - `OpenTelemetry.ResourceDetectors.Process` from `0.1.0-alpha.2` to `0.1.0-alpha.3`.
  - `OpenTelemetry.ResourceDetectors.ProcessRuntime` from `0.1.0-alpha.2` to `0.1.0-alpha.3`.
- .NET only, following packages updated
  - `OpenTelemetry.Instrumentation.AspNetCore` from `1.7.1` to `1.8.0`,
  - `OpenTelemetry.Instrumentation.EntityFrameworkCore` from `1.0.0-beta.10`
    to `1.0.0-beta.11`,
  - `OpenTelemetry.ResourceDetectors.Container` from `1.0.0-beta.6` to `1.0.0-beta.7`.
- .NET Framework only, following packages updated
  - `Google.Protobuf` updated from `3.25.2` to `3.27.1`,
  - `Grpc.Core.Api` from `2.60.0` to `2.62.0`,
  - `Microsoft.Extensions.DependencyInjection.Abstractions` from `8.0.0` to `8.0.1`,
  - `Microsoft.Extensions.Options` from `8.0.1` to `8.0.2`,
  - `Microsoft.Extensions.Logging.Abstractions` from `8.0.0` to `8.0.1`,
  - `OpenTelemetry.Instrumentation.AspNet` from `1.7.0-beta.2` to `1.8.0-beta.1`,
  - `System.Text.Json` from `8.0.1` to `8.0.3`.

### Fixed

- Resolved a crash issue caused by `System.IO.FileLoadException` for
  `Microsoft.Extensions*.dll` libraries. This issue was due to a conflict with
  runtime store libraries, impacting applications with mismatched dependency
  versions. This fix enhances stability by addressing the underlying
  compatibility concerns. For details see:
  ([#3075](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/issues/3075),
  [#3168](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/issues/3168))

## [1.4.0](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.4.0)

### Added

- Support for `OTEL_DOTNET_AUTO_SQLCLIENT_SET_DBSTATEMENT_FOR_TEXT`
  and `OTEL_DOTNET_AUTO_ENTITYFRAMEWORKCORE_SET_DBSTATEMENT_FOR_TEXT`
  environment variables which controls whether the `db.statement`
  attribute is set for SQL statements for SQL Client and Entity Framework Core
  instrumentations. The default value for both environment variables is `false`
  due to the risk of leaking sensitive information in the collected database queries.

### Changed

- Changed supported method parameters for plugins
  - from `OpenTelemetry.Instrumentation.GrpcNetClient.GrpcClientInstrumentationOptions`
    to `OpenTelemetry.Instrumentation.GrpcNetClient.GrpcClientTraceInstrumentationOptions`,
  - from `OpenTelemetry.Instrumentation.SqlClient.SqlClientInstrumentationOptions`
    to `OpenTelemetry.Instrumentation.SqlClient.SqlClientTraceInstrumentationOptions`.

#### Dependency updates

- Following packages updated
  - `OpenTelemetry.ResourceDetectors.Azure` from `1.0.0-beta.4` to `1.0.0-beta.5`,
  - `OpenTelemetry.ResourceDetectors.Container` from `1.0.0-beta.5` to `1.0.0-beta.6`.
  - `OpenTelemetry.Instrumentation.Http` from `1.7.0` to `1.7.1`,
  - `OpenTelemetry.Instrumentation.SqlClient` from `1.6.0-beta.3` to `1.7.0-beta.1`,
  - `OpenTelemetry.Instrumentation.Wcf` from `1.0.0-rc.14` to `1.0.0-rc.15`,
- .NET only, following packages updated
  - `OpenTelemetry.Instrumentation.AspNetCore` from `1.7.0` to `1.7.1`,
  - `OpenTelemetry.Instrumentation.EntityFrameworkCore` from `1.0.0-beta.9` to `1.0.0-beta.10`,
  - `OpenTelemetry.Instrumentation.GrpcNetClient` from `1.6.0-beta.3` to `1.7.0-beta.1`.
- .NET Framework only, following packages updated
  - `OpenTelemetry.Instrumentation.AspNet` from `1.7.0-beta.1` to `1.7.0-beta.2`.

### Removed

- Container resource detector will be not executed on .NET Framework.
  It was not giving any results before changes.

### Fixed

- Fix ASP.NET Core traces instrumentation for .NET7. It is now using native
  support by `Microsoft.AspNetCore` instead of `OpenTelemetry.Instrumentation.AspNetCore`.

## [1.3.0](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.3.0)

- [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.7.0`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.7.0)
- `System.Diagnostics.DiagnosticSource`: [`8.0.0`](https://www.nuget.org/packages/System.Diagnostics.DiagnosticSource/8.0.0)

### Added

- Support for Host, Process, and Process Runtime resource detectors.
- Support for `OpenTelemetry.Instrumentation.AspNet.AspNetMetricsInstrumentationOptions`
  for plugins.
- Support for [Confluent.Kafka](https://www.nuget.org/packages/Confluent.Kafka)
  traces instrumentation from 1.4.0 to 3.0.0 (excluding).

### Changed

- Changed minimal supported version of `Microsoft.Extensions.Logging`
  for `ILOGGER` instrumentation from `6.0.0` to `8.0.0`.
- Changed supported method parameters for plugins
  - from `OpenTelemetry.Instrumentation.AspNetCore.AspNetCoreInstrumentationOptions`
    to `OpenTelemetry.Instrumentation.AspNetCore.AspNetCoreTraceInstrumentationOptions`,
  - from `OpenTelemetry.Instrumentation.Http.HttpClientInstrumentationOptions`
    to `OpenTelemetry.Instrumentation.Http.HttpClientTraceInstrumentationOptions`.

#### Dependency updates

- Updated [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.7.0`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.7.0).
- Following packages updated
  - `OpenTelemetry.Exporter.Prometheus.HttpListener` from `1.6.0-rc.1` to `1.7.0-rc.1`,
  - `OpenTelemetry.Instrumentation.Http` from `1.6.0` to `1.7.0`,
  - `OpenTelemetry.Instrumentation.Process` from `0.5.0-beta.3` to `0.5.0-beta.4`,
  - `OpenTelemetry.Instrumentation.Quartz` from `1.0.0-alpha.3` to `1.0.0-beta.1`,
  - `OpenTelemetry.Instrumentation.Runtime` from `1.5.1` to `1.7.0`,
  - `OpenTelemetry.Instrumentation.SqlClient` from `1.6.0-beta.2` to `1.6.0-beta.3`,
  - `OpenTelemetry.Instrumentation.StackExchangeRedis` from `1.0.0-rc9.12` to `1.0.0-rc9.13`,
  - `OpenTelemetry.Instrumentation.Wcf` from `1.0.0-rc.13` to `1.0.0-rc.14`,
  - `OpenTelemetry.Shims.OpenTracing` from `1.6.0-beta.1` to `1.7.0-beta.1`,
  - `OpenTelemetry.ResourceDetectors.Azure` from `1.0.0-beta.3` to `1.0.0-beta.4`,
  - `OpenTelemetry.ResourceDetectors.Container` from `1.0.0-beta.4` to `1.0.0-beta.5`,
  - `OpenTelemetry.ResourceDetectors.ProcessRuntime` from `0.1.0-alpha.1` to `0.1.0-alpha.2`.
- .NET only, following packages updated
  - `Google.Protobuf` updated from `3.19.4` to `3.22.5`.
  - `Microsoft.Extensions.Configuration` from `3.1.0` to `8.0.0`,
  - `Microsoft.Extensions.Configuration.Abstractions` from `3.1.0` to `8.0.0`,
  - `Microsoft.Extensions.Configuration.Binder` from `3.1.0` to `8.0.0`,
  - `Microsoft.Extensions.DependencyInjection` from `3.1.0` to `8.0.0`,
  - `Microsoft.Extensions.DependencyInjection.Abstractions` from `3.1.0` to `8.0.0`,
  - `Microsoft.Extensions.Logging` from `6.0.0` to `8.0.0`,
  - `Microsoft.Extensions.Options` from `3.1.0` to `8.0.0`,
  - `Microsoft.Extensions.Options.ConfigurationExtensions` from `3.1.0` to `8.0.0`,
  - `Microsoft.Extensions.Primitives` from `3.1.0` to `8.0.0`,
  - `OpenTelemetry.Instrumentation.AspNetCore` from `1.6.0-beta.3` to `1.7.0`,
  - `OpenTelemetry.Instrumentation.EntityFrameworkCore` from `1.0.0-beta.8` to `1.0.0-beta.9`.
- .NET Framework only, following packages updated
  - `Google.Protobuf` updated from `3.25.1` to `3.25.2`,
  - `Grpc.Core.Api` from `2.59.0` to `2.60.0`,
  - `Microsoft.Extensions.Configuration.Binder` from `8.0.0` to `8.0.1`,
  - `Microsoft.Extensions.Options` from `8.0.0` to `8.0.1`,
  - `OpenTelemetry.Instrumentation.AspNet` from `1.6.0-beta.2` to `1.7.0-beta.1`,
  - `System.Text.Json` from `8.0.0` to `8.0.1`.

### Removed

Removed support for `Microsoft.Extensions.Logging`
for `ILOGGER` for versions older than `8.0.0`.

### Fixed

- Set `service.name` resource attribute before invoking the plugin.

## [1.2.0](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.2.0)

- [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.6.0`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.6.0)
- `System.Diagnostics.DiagnosticSource`: [`8.0.0`](https://www.nuget.org/packages/System.Diagnostics.DiagnosticSource/8.0.0)

### Added

- Add support for .NET 8.
- Added support for [System.Data.SqlClient](https://www.nuget.org/packages/System.Data.SqlClient/)
  (NuGet package) traces instrumentation from `4.8.5`.
- Ability to update installation via PS module (`OpenTelemetry.DotNet.Auto.psm1`).

### Changed

#### Dependency updates

- .NET Framework only, `Grpc.Core.Api` updated from `2.57.0` to `2.59.0`.
- .NET only, `OpenTelemetry.Instrumentation.EntityFrameworkCore` updated
  from `1.0.0-beta.7` to `1.0.0-beta.8`.
- .NET only, `OpenTelemetry.Instrumentation.AspNetCore` updated
  from `1.5.1-beta.1` to `1.6.0-beta.3`.
- `OpenTelemetry.Instrumentation.GrpcNetClient`,
  and `OpenTelemetry.Instrumentation.Http`
  updated from `1.5.1-beta.1` to `1.6.0-beta.3`.
- `OpenTelemetry.Instrumentation.SqlClient` updated from `1.5.1-beta.1` to `1.6.0-beta.2`.
- .NET only, `OpenTelemetry.Instrumentation.StackExchangeRedis` updated
  from `1.0.0-rc9.10` to `1.0.0-rc9.12`.
- .NET Framework only, `Google.Protobuf` updated from `3.24.4` to `3.25.1`.
- .NET Framework only, `OpenTelemetry.Instrumentation.AspNet` and
  `OpenTelemetry.Instrumentation.AspNet.TelemetryHttpModule` updated from
  `1.6.0-beta.1` to `1.6.0-beta.2`.
- `OpenTelemetry.Instrumentation.Wcf` updated from `1.0.0-rc.12` to `1.0.0-rc.13`.
- .NET Framework only, following packages updated
  - `Microsoft.Bcl.AsyncInterfaces` from `7.0.0` to `8.0.0`,
  - `Microsoft.Extensions.Configuration` from `7.0.0` to `8.0.0`,
  - `Microsoft.Extensions.Configuration.Abstractions` from `7.0.0` to `8.0.0`,
  - `Microsoft.Extensions.Configuration.Binder` from `7.0.4` to `8.0.0`,
  - `Microsoft.Extensions.DependencyInjection` from `7.0.0` to `8.0.0`,
  - `Microsoft.Extensions.DependencyInjection.Abstractions` from `7.0.0` to `8.0.0`,
  - `Microsoft.Extensions.Logging` from `7.0.0` to `8.0.0`,
  - `Microsoft.Extensions.Options` from `7.0.1` to `8.0.0`,
  - `Microsoft.Extensions.Options.ConfigurationExtensions` from `7.0.0` to `8.0.0`,
  - `Microsoft.Extensions.Primitives` from `7.0.0` to `8.0.0`,
  - `System.Text.Encodings.Web` from `7.0.0` to `8.0.0`,
  - `System.Text.Json` from `7.0.3` to `8.0.0`.
- Following packages updated
  - `Microsoft.Extensions.Logging.Abstractions` from `7.0.1` to `8.0.0`,
  - `Microsoft.Extensions.Logging.Configuration` from `7.0.0` to `8.0.0`,
  - `System.Diagnostics.DiagnosticSource` from `7.0.2` to `8.0.0`.

### Removed

- Removed support for `OpenTelemetry.Instrumentation.AspNetCore.AspNetCoreMetricsInstrumentationOptions`
  for plugins.

## [1.1.0](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.1.0)

### Added

- Added support for `Elastic.Transport` traces instrumentation 0.4.16+.
  `Elastic.Clients.Elasticsearch` 8.10.0+ traces instrumentation is covered by
  `Elastic.Transport` traces instrumentation.
- Added `telemetry.distro.name` resource attribute. The value is set to `opentelemetry-dotnet-instrumentation`.

### Changed

- Change telemetry resource attribute name from `telemetry.auto.version` to `telemetry.distro.version`.

#### Dependency updates

- .NET Framework only, `Google.Protobuf` updated from `3.24.3` to `3.24.4`.
- .NET Framework only, `OpenTelemetry.Instrumentation.AspNet` and
  `OpenTelemetry.Instrumentation.AspNet.TelemetryHttpModule` updated from
  `1.0.0-rc9.9` to `1.6.0-beta.1`.

### Fixed

- Fixed log emission issue which resulted in same logs being exported multiple
  times for ASP.NET Core 6.0 apps when bytecode instrumentation was enabled
  and `WebApplicationBuilder` was used.

## [1.0.2](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.0.2)

### Fixed

- Fixed log emission issue for ASP.NET Core 6.0 apps and enhanced diagnostics.

## [1.0.1](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.0.1)

### Changed

#### Dependency updates

- .NET Framework only, `Google.Protobuf` updated from `3.24.2` to `3.24.3`.
- `OpenTelemetry.ResourceDetectors.Azure` updated from `1.0.0-beta.2` to `1.0.0-beta.3`.

### Fixed

- Fixed Rule checking System.Diagnostics.DiagnosticSource version for net7.0
  failing on correct configuration [#2950](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/issues/2950).

## [1.0.0](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.0.0)

This release is built on top of [OpenTelemetry .NET](https://github.com/open-telemetry/opentelemetry-dotnet):

- [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.6.0`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.6.0)
- `System.Diagnostics.DiagnosticSource`: [`7.0.2`](https://www.nuget.org/packages/System.Diagnostics.DiagnosticSource/7.0.2)

### Added

- Added support for Azure SDK traces instrumentation on .NET Framework.
- Added support for `WCFCLIENT` instrumentation on .NET.

### Changed

- Updated [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.6.0`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.6.0).
- [MySql.Data](https://www.nuget.org/packages/MySql.Data/) instrumentation is now
  supported from version 8.1.0 working on .NET.
- OpenTracing spans are registered under `opentracing-shim` name
  instead of `OpenTelemetry.AutoInstrumentation.OpenTracingShim`.

### Removed

- Removed [MySql.Data](https://www.nuget.org/packages/MySql.Data/) instrumentation
  for versions 6.10.7-8.0.33.
- Removed support for `OpenTelemetry.Instrumentation.MySqlData.MySqlDataInstrumentationOptions`
  for plugins.

### Fixed

- Fixed instrumentation loading issue where delayed instrumentation initialization
  could not bootstrap both traces and metrics.
  Affected scope: ASP.NET Core and HttpClient instrumentations.
- Fixed `ILogger` log instrumentation issue that caused logs to be exported
  multiple times.

## [1.0.0-rc.2](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.0.0-rc.2)

### Added

- Support for Azure App Service resource detector.

- Added `BeforeConfigureTracerProvider`, `BeforeConfigureMeterProvider`,
  `TracerProviderInitialized` and `MeterProviderInitialized` for plugins.
  See [plugins documentation](./docs/plugins.md) for details.
- Added support for Azure SDK traces instrumentation on .NET.

### Changed

- In plugins `ConfigureTracerProvider` and `ConfigureMeterProvider` are changed
  now to `AfterConfigureTracerProvider` and `AfterConfigureMeterProvider`.
  See [plugins documentation](./docs/plugins.md) for details.
- Minimal version of `Grpc.Net.Client` supported on .NET updated to `2.52.0`.

### Fixed

- `OTEL_DOTNET_AUTO_EXCLUDE_PROCESSES` works correctly when .NET CLR Profiler
  is not enabled.
- Fixed manual tracing when instrumented project is referencing
  `System.Diagnostics.DiagnosticSource` `7.0.2`
  [#2780](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/issues/2780).

## [1.0.0-rc.1](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v1.0.0-rc.1)

This release is built on top of [OpenTelemetry .NET](https://github.com/open-telemetry/opentelemetry-dotnet):

- [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.5.1`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.5.1)
- `System.Diagnostics.DiagnosticSource`: [`7.0.0`](https://www.nuget.org/packages/System.Diagnostics.DiagnosticSource/7.0.0)

### Added

- The environment variable `OTEL_DOTNET_AUTO_FAIL_FAST_ENABLED` could be
  used to enable or disable the failing process when
  automatic instrumentation cannot be executed.
- Add support for MySqlConnector traces instrumentation.

### Changed

- Updated [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.5.1`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.5.1).
- ASP.NET instrumentation no longer requires manual modification
  of config files to include `TelemetryHttpModule`.
- Parameter for `ConfigureTracesOptions` extension point for StackExchangeRedis
  changed type from `OpenTelemetry.Instrumentation.StackExchangeRedis.StackExchangeRedisCallsInstrumentationOptions`
  to `OpenTelemetry.Instrumentation.StackExchangeRedis.StackExchangeRedisInstrumentationOptions`.
- `WCF` instrumentation split to `WCFCLIENT` and `WCFSERVICE`.
  Both supported only on .NET Framework.
- `WCFCLIENT` and `WCFSERVICE` no longer requires manual modification
  of config files to include `TelemetryEndpointBehaviorExtensionElement`.
- [GraphQL](https://www.nuget.org/packages/GraphQL/) instrumentation is now
  supported from version 7.5.0 working on .NET.

### Removed

- Removed `WCF` instrumentation for Core WCF Client working on .NET.
- Removed [GraphQL](https://www.nuget.org/packages/GraphQL/) instrumentation
  for versions 2.3.0-2.4.*.

### Known issues

- Lack of support for MySql.Data 8.0.33. See [#2542](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/issues/2542).

## [0.7.0](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v0.7.0)

### Added

- Stability status added to the documentation.
- Support `OTEL_LOG_LEVEL` to configure SDK logging level.
- Fallback for the service name.
  If the service name is not configured, the automatic instrumentation uses
  the entry assembly name instead, only falling back to the process name
  in case of an error. If the application uses .NET Framework and is hosted
  on IIS, the service name is determined using  `SiteName/ApplicationVirtualPath`.
- Add MongoDB instrumentation support for .NET Framework.
- Added a rule engine to validate potential conflicts and unsupported scenarios,
  ensuring back off instead of crashing, improving overall stability.
- The environment variable `OTEL_DOTNET_AUTO_RULE_ENGINE_ENABLED` could be
  used to enable or disable the rule engine.
- Support for Container resource detector.
- Support for enabling well known resource detectors
  by using the environment variables
  - `OTEL_DOTNET_AUTO_RESOURCE_DETECTOR_ENABLED`
  - `OTEL_DOTNET_AUTO_{0}_RESOURCE_DETECTOR_ENABLED`.

### Removed

- Remove support for enabling debugging mode with `OTEL_DOTNET_AUTO_DEBUG`.
- Removed `OTEL_DOTNET_AUTO_INTEGRATIONS_FILE` as a required environment
  variable for bytecode instrumentation setup

## [0.6.0](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v0.6.0)

This release is built on top of [OpenTelemetry .NET](https://github.com/open-telemetry/opentelemetry-dotnet):

- [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.4.0`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.4.0)
- `System.Diagnostics.DiagnosticSource`: [`7.0.0`](https://www.nuget.org/packages/System.Diagnostics.DiagnosticSource/7.0.0)

### Changed

- Updated [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.4.0`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.4.0).

## [0.6.0-beta.2](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v0.6.0-beta.2)

This beta release is built on top of [OpenTelemetry .NET](https://github.com/open-telemetry/opentelemetry-dotnet):

- [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.4.0-rc.4`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.4.0-rc.4)
- `System.Diagnostics.DiagnosticSource`: [`7.0.0`](https://www.nuget.org/packages/System.Diagnostics.DiagnosticSource/7.0.0)

### Added

- Support for systems with glibc versions 2.17-2.29.

### Changed

- Updated [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.4.0-rc.4`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.4.0-rc.4).
- Replace `OTEL_DOTNET_AUTO_LEGACY_SOURCES` with `OTEL_DOTNET_AUTO_TRACES_ADDITIONAL_LEGACY_SOURCES`.
- Updated the shared store to correctly support
  [framework roll-forward](https://learn.microsoft.com/en-us/dotnet/core/versions/selection#framework-dependent-apps-roll-forward)
  from `net6.0` to `net7.0`.

### Removed

- Remove support for plugin method `ConfigureMetricsOptions(OpenTelemetry.Instrumentation.Process.ProcessInstrumentationOptions)`.

### Fixed

- Fix location of `OpenTelemetry.AutoInstrumentation.Native.so` for `linux-musl-x64`.
- Fix issues when instrumenting `dotnet` CLI
  [#1477](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/issues/1744).

## [0.6.0-beta.1](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v0.6.0-beta.1)

This beta release is built on top of [OpenTelemetry .NET](https://github.com/open-telemetry/opentelemetry-dotnet):

- [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.4.0-rc.3`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.4.0-rc.3)
- `System.Diagnostics.DiagnosticSource`: [`7.0.0`](https://www.nuget.org/packages/System.Diagnostics.DiagnosticSource/7.0.0)

### Added

- Support configuring `OTEL_*` settings using `App.config` and `Web.config`.
- Add support for Quartz traces instrumentation.
- Add support for EntityFrameworkCore traces instrumentations.
- Add plugin support for
  `ResourceBuilder ConfigureResource(ResourceBuilder builder)`.

### Changed

- Updated [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.4.0-rc.3`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.4.0-rc.3)
- Move `OpenTelemetry.AutoInstrumentation.Native.so` to `linux-x64` directory
  in `tracer-home` for Linux glibc, `OpenTelemetry.AutoInstrumentation.Native.so`
  to `linux-musl-x64` for Linux musl and
  `OpenTelemetry.AutoInstrumentation.Native.dylib`
  to `osx-x64` for MacOS.
- Change the way to manage enabled instrumentations. The following environmental
  variables:
  - `OTEL_DOTNET_AUTO_TRACES_ENABLED_INSTRUMENTATIONS`,
  - `OTEL_DOTNET_AUTO_TRACES_DISABLED_INSTRUMENTATIONS`,
  - `OTEL_DOTNET_AUTO_METRICS_ENABLED_INSTRUMENTATIONS`,
  - `OTEL_DOTNET_AUTO_METRICS_DISABLED_INSTRUMENTATIONS`,
  - `OTEL_DOTNET_AUTO_LOGS_ENABLED_INSTRUMENTATIONS`,
  - `OTEL_DOTNET_AUTO_LOGS_DISABLED_INSTRUMENTATIONS`

  are replaced by:

  - `OTEL_DOTNET_AUTO_INSTRUMENTATION_ENABLED`,
  - `OTEL_DOTNET_AUTO_TRACES_INSTRUMENTATION_ENABLED`,
  - `OTEL_DOTNET_AUTO_TRACES_{0}_INSTRUMENTATION_ENABLED`,
  - `OTEL_DOTNET_AUTO_METRICS_INSTRUMENTATION_ENABLED`,
  - `OTEL_DOTNET_AUTO_METRICS_{0}_INSTRUMENTATION_ENABLED`,
  - `OTEL_DOTNET_AUTO_LOGS_INSTRUMENTATION_ENABLED`,
  - `OTEL_DOTNET_AUTO_LOGS_{0}_INSTRUMENTATION_ENABLED`.

- Change instrumentation id for ASP.NET Core traces and metrics instrumentation
  from `AspNet` to `ASPNETCORE`.

### Fixed

- Fix console error messages `Log: Exception creating FileSink`
 [#1885](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/issues/1885)

## [0.5.1-beta.3](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v0.5.1-beta.3)

This beta release is built on top of [OpenTelemetry .NET](https://github.com/open-telemetry/opentelemetry-dotnet):

- [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.4.0-rc.1`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.4.0-rc.1)
- `System.Diagnostics.DiagnosticSource`: [`7.0.0`](https://www.nuget.org/packages/System.Diagnostics.DiagnosticSource/7.0.0)

### Added

- Add support for NServiceBus metrics and traces instrumentations.
- Add support for Elasticsearch traces instrumentations.
- Add plugin support for
 `ConfigureTracesOptions(StackExchangeRedisCallsInstrumentationOptions options)`.
- Add plugin support for
 `ConfigureMetricsOptions(AspNetCoreMetricsInstrumentationOptions options)`.
- Add automatic assembly redirection for .NET Framework applications. The redirection
 can be enabled or disabled via the
 `OTEL_DOTNET_AUTO_NETFX_REDIRECT_ENABLED` environment variable.
 See the [additional settings](./docs/config.md#additional-settings) table for details.
- Add automatic Global Assembly Cache (GAC) registration, of the distributed
 .NET Framework assemblies, to the PowerShell installation module.

### Changed

- Updated [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.4.0-rc.1`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.4.0-rc.1)

### Removed

- Remove support for Jaeger exporter.

### Fixed

- Fix WCF instrumentation on .NET Framework.

## [0.5.1-beta.2](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v0.5.1-beta.2)

### Added

- Add support for `OTEL_TRACES_SAMPLER` and `OTEL_TRACES_SAMPLER_ARG`.
- Add `Initializing` plugin extension point
  that is invoked before OpenTelemetry SDK configuration.

## [0.5.1-beta.1](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v0.5.1-beta.1)

This beta release is built on top of [OpenTelemetry .NET](https://github.com/open-telemetry/opentelemetry-dotnet):

- [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.4.0-beta.3`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.4.0-beta.3)
- `System.Diagnostics.DiagnosticSource`: [`7.0.0`](https://www.nuget.org/packages/System.Diagnostics.DiagnosticSource/7.0.0)

### Added

- Add support for `OTEL_BSP_SCHEDULE_DELAY`, `OTEL_BSP_EXPORT_TIMEOUT`,
  `OTEL_BSP_MAX_QUEUE_SIZE`, `OTEL_BSP_MAX_EXPORT_BATCH_SIZE`.
- Add support for `OTEL_METRIC_EXPORT_TIMEOUT`.
- Add support for `OTEL_ATTRIBUTE_VALUE_LENGTH_LIMIT`, `OTEL_ATTRIBUTE_COUNT_LIMIT`,
  `OTEL_SPAN_ATTRIBUTE_VALUE_LENGTH_LIMIT`, `OTEL_SPAN_ATTRIBUTE_COUNT_LIMIT`,
  `OTEL_SPAN_EVENT_COUNT_LIMIT`, `OTEL_SPAN_LINK_COUNT_LIMIT`,
  `OTEL_EVENT_ATTRIBUTE_COUNT_LIMIT`, `OTEL_LINK_ATTRIBUTE_COUNT_LIMIT`
  for `otlp` exporter.

### Changed

- Updated [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.4.0-beta.3`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.4.0-beta.3)
- Updated plugins method signature to overwrite OpenTelemetry .NET SDK exporters'
  and instrumentations' options. `ConfigureOptions` changed to `ConfigureTracesOptions`,
  `ConfigureMetricsOptions` or `ConfigureLogsOptions`.

## [0.5.0](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v0.5.0)

The is the first production-ready (non-beta) release.
It is not stable yet.

### Added

- Add support for .NET 7.
- Add support for `OTEL_DOTNET_AUTO_LOGS_ENABLED`.
- Add error log if bytecode instrumentation type
  is missing all instrumentation methods.
- Plugins can overwrite OpenTelemetry .NET SDK exporters' and instrumentations'
  options.

### Changed

- Replace `OTEL_DOTNET_AUTO_LOAD_TRACER_AT_STARTUP` with `OTEL_DOTNET_AUTO_TRACES_ENABLED`
  and `OTEL_DOTNET_AUTO_LOAD_METER_AT_STARTUP` with `OTEL_DOTNET_AUTO_METRICS_ENABLED`.
- Disable OpenTracing by default. OpenTracing can be re-enabled via `OTEL_DOTNET_AUTO_OPENTRACING_ENABLED`.
- GraphQL exceptions are recorded as OTel events.
- `DOTNET_STARTUP_HOOKS` required value changed to `$INSTALL_DIR/net/OpenTelemetry.AutoInstrumentation.StartupHook.dll`.

### Removed

- Remove support for .NET Core 3.1.
- Remove support for `OTEL_DOTNET_AUTO_HTTP2UNENCRYPTEDSUPPORT_ENABLED`.
- Remove support for `OTEL_DOTNET_AUTO_ENABLED`.
  Use `CORECLR_ENABLE_PROFILING` or `COR_ENABLE_PROFILING` instead.
- Remove support for `OTEL_DOTNET_AUTO_INCLUDE_PROCESSES`.

### Fixed

- Fix the IIS registration in the PowerShell script module for Windows Server 2016.
- Fix the IIS unregistration in the PowerShell script module.
- Get rid of unnecessary service restarts during the IIS unregistration,
  in the PowerShell script module.
- `OTEL_DOTNET_AUTO_TRACES_ENABLED` is also respected by bytecode instrumentations.

## [0.4.0-beta.1](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v0.4.0-beta.1)

### Added

- Add WCF traces instrumentation (server-side for .NET Framework, client-side
  for both .NET Core and .NET Framework).
- Support ASP.NET Core OpenTelemetry Log exporter related environment variables:
  - `OTEL_LOGS_EXPORTER`,
  - `OTEL_DOTNET_AUTO_LOGS_CONSOLE_EXPORTER_ENABLED`,
  - `OTEL_DOTNET_AUTO_LOGS_ENABLED_INSTRUMENTATIONS`,
  - `OTEL_DOTNET_AUTO_LOGS_DISABLED_INSTRUMENTATIONS`,
  - `OTEL_DOTNET_AUTO_LOGS_INCLUDE_FORMATTED_MESSAGE`.
- Support `OTEL_DOTNET_AUTO_GRAPHQL_SET_DOCUMENT` (default value: `false`)
  environment variable which controls whether `graphql.document` attribute
  is set.
- Add ILogger logging instrumentation for .NET Core 3.1+.  
- Add [telemetry resource attributes](https://github.com/open-telemetry/opentelemetry-specification/tree/v1.13.0/specification/resource/semantic_conventions#telemetry-sdk).
- Add support for the `b3` propagator.
- Add MassTransit traces instrumentation.
- Add `OpenTelemetry.AutoInstrumentation` Nuget package.
- Support for Process metrics collection using
  the `OpenTelemetry.Instrumentation.Process` package.
- Add Shell scripts for downloading and installing OpenTelemetry .NET Automatic
  Instrumentation and instrumenting .NET applications.
- Add PowerShell script module for downloading and installing
  OpenTelemetry .NET Automatic Instrumentation
  and instrumenting .NET applications.

### Changed

- Replaced `OTEL_DOTNET_AUTO_TRACES_PLUGINS` and `OTEL_DOTNET_AUTO_METRICS_PLUGINS`
  with new environment variable `OTEL_DOTNET_AUTO_PLUGINS`.
- Adjusted tags for MongoDB integration. See [pull request](https://github.com/jbogard/MongoDB.Driver.Core.Extensions.DiagnosticSources/pull/18)
  for more details.
- Extend MySql.Data traces instrumentation for versions 8.0.31+.
  Versions 8.0.31+ require bytecode instrumentation.

### Removed

- Removed support for MongoDB integration for [MongoDB.Driver.Core](https://www.nuget.org/packages/MongoDB.Driver.Core)
  prior to 2.13.3.

### Fixed

- Log folder structure is fully created on Linux.
- Update GraphQL instrumentation to follow the [OpenTelemetry semantic conventions](https://github.com/open-telemetry/opentelemetry-specification/blob/v1.13.0/specification/trace/semantic_conventions/instrumentation/graphql.md).
- Fixed the race between requesting ReJIT of methods targeted for bytecode
 instrumentation and their first execution. The race allowed, in rare occasions,
 for the first few executions of the method to not be instrumented. See
 issue [#1242](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/issues/1242).
- Span kind for GraphQL instrumentation is set as span property instead of attribute.
- Application crash if "wrapper type" from bytecode instrumentation is missing
 [#1469](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/issues/1469).

## [0.3.1-beta.1](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v0.3.1-beta.1)

This release is built on top of [OpenTelemetry .NET](https://github.com/open-telemetry/opentelemetry-dotnet):

- [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.3.1`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.3.1)
- `System.Diagnostics.DiagnosticSource`: [`6.0.0`](https://www.nuget.org/packages/System.Diagnostics.DiagnosticSource/6.0.0)

### Added

- Add support for Alpine.
- Add strong name signature to the OpenTelemetry.AutoInstrumentation assembly used
  on the .NET Framework.

### Changed

- Extend StackExchange.Redis traces instrumentation for versions 2.6.66+.
- Updated [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.3.1`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.3.1)

## [0.3.0-beta.1](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v0.3.0-beta.1)

This release add various new instrumentations and more propagation options.

### Added

- Add Grpc.Net.Client traces instrumentation.
- Add MySql.Data traces instrumentation.
- Add Npgsql traces instrumentation.
- Add StackExchange.Redis traces instrumentation.
- Add configuration option `none` to `OTEL_DOTNET_AUTO_TRACES_ENABLED_INSTRUMENTATIONS`
  and `OTEL_DOTNET_AUTO_METRICS_ENABLED_INSTRUMENTATIONS`.
- Add support for the `b3multi` propagator.
- Add support for the `OTEL_PROPAGATORS` environment variable.
  Supported configuration options are `b3multi`, `baggage`, `tracecontext`.
  Default is `tracecontext,baggage`.

### Changed

- Renamed `OTEL_DOTNET_AUTO_TRACES_ENABLED` to `OTEL_DOTNET_AUTO_ENABLED` since
  it controls enabling or disabling the CLR profiler independent of the signal
  type.
- `OTEL_DOTNET_AUTO_TRACES_ENABLED_INSTRUMENTATIONS` default value is changed
  to include all of the available instrumentations.
- `OTEL_DOTNET_AUTO_METRICS_ENABLED_INSTRUMENTATIONS` default value is changed
  to include all of the available instrumentations.
- Changed Tracing sampler from `always_on` to `parentbased_always_on`.
  See [the OpenTelemetry specification](https://github.com/open-telemetry/opentelemetry-specification/blob/6ce62202e5407518e19c56c445c13682ef51a51d/specification/sdk-environment-variables.md?plain=1#L46)
  for more details.

## Removed

- Remove `OTEL_DOTNET_AUTO_DOMAIN_NEUTRAL_INSTRUMENTATION` configuration
  as it is not needed.
- Remove `OTEL_DOTNET_AUTO_{0}_ENABLED` configuration,
  use `OTEL_DOTNET_AUTO_[TRACES/METRICS]_[ENABLED/DISABLED]_INSTRUMENTATIONS`
  instead.
- Remove `OTEL_DOTNET_AUTO_METRICS_ENABLED` configuration as it is not needed.

## [0.2.0-beta.1](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v0.2.0-beta.1)

The main feature of this release is the support for the metrics signal.

This release is built on top of [OpenTelemetry .NET](https://github.com/open-telemetry/opentelemetry-dotnet):

- [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.3.0`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.3.0)
- `System.Diagnostics.DiagnosticSource`: [`6.0.0`](https://www.nuget.org/packages/System.Diagnostics.DiagnosticSource/6.0.0)

You can find all OpenTelemetry references in
[OpenTelemetry.AutoInstrumentation.csproj](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/blob/v0.2.0-beta.1/src/OpenTelemetry.AutoInstrumentation/OpenTelemetry.AutoInstrumentation.csproj).

### Added

- Add MongoDB instrumentation support from .NET Core 3.1+.
- Support for OpenTelemetry metric exporter related environment variables:
  - `OTEL_DOTNET_AUTO_METRICS_ENABLED`,
  - `OTEL_DOTNET_AUTO_LOAD_METER_AT_STARTUP`,
  - `OTEL_METRICS_EXPORTER`,
  - `OTEL_DOTNET_AUTO_METRICS_CONSOLE_EXPORTER_ENABLED`,
  - `OTEL_DOTNET_AUTO_METRICS_ENABLED_INSTRUMENTATIONS`,
  - `OTEL_DOTNET_AUTO_METRICS_DISABLED_INSTRUMENTATIONS`,
  - `OTEL_DOTNET_AUTO_METRICS_PLUGINS`,
  - `OTEL_DOTNET_AUTO_METRICS_ADDITIONAL_SOURCES`.
- Support for .NET Runtime metrics collection using
  the `OpenTelemetry.Instrumentation.Runtime` package.
- Support for ASP.NET and HttpClient metrics instrumentations.
- Support for Prometheus Exporter HttpListener version.
- `OTEL_DOTNET_AUTO_INTEGRATIONS_FILE` can accept multiple filepaths
  delimited by the platform-specific path separator
  (`;` on Windows, `:` on Linux and macOS).
- Support for metric exporter interval using environment variable:
  `OTEL_METRIC_EXPORT_INTERVAL`.

### Changed

- Rename generic environment variables to include trace.
  - `OTEL_DOTNET_AUTO_ENABLED` &#8594; `OTEL_DOTNET_AUTO_TRACES_ENABLED`,
  - `OTEL_DOTNET_AUTO_LOAD_AT_STARTUP` &#8594; `OTEL_DOTNET_AUTO_LOAD_TRACER_AT_STARTUP`,
  - `OTEL_DOTNET_AUTO_CONSOLE_EXPORTER_ENABLED` &#8594; `OTEL_DOTNET_AUTO_TRACES_CONSOLE_EXPORTER_ENABLED`,
  - `OTEL_DOTNET_AUTO_ENABLED_INSTRUMENTATIONS` &#8594; `OTEL_DOTNET_AUTO_TRACES_ENABLED_INSTRUMENTATIONS`,
  - `OTEL_DOTNET_AUTO_DISABLED_INSTRUMENTATIONS` &#8594; `OTEL_DOTNET_AUTO_TRACES_DISABLED_INSTRUMENTATIONS`,
  - `OTEL_DOTNET_AUTO_INSTRUMENTATION_PLUGINS` &#8594; `OTEL_DOTNET_AUTO_TRACES_PLUGINS`,
  - `OTEL_DOTNET_AUTO_ADDITIONAL_SOURCES` &#8594; `OTEL_DOTNET_AUTO_TRACES_ADDITIONAL_SOURCES`.
  
### Removed

- Support for .NET 5.0

### Fixed

- Use `,` as separator, as documented, instead of `;`, for:
  - `OTEL_DOTNET_AUTO_INCLUDE_PROCESSES`,
  - `OTEL_DOTNET_AUTO_EXCLUDE_PROCESSES`,
  - `OTEL_DOTNET_AUTO_TRACES_DISABLED_INSTRUMENTATIONS`.
- Remove invalid instrumentation for `MongoDB.Driver.Core` <2.3.0.

## [0.1.0-beta.1](https://github.com/open-telemetry/opentelemetry-dotnet-instrumentation/releases/tag/v0.1.0-beta.1)

The is an initial, official beta release,
built on top of [OpenTelemetry .NET](https://github.com/open-telemetry/opentelemetry-dotnet):

- [Core components](https://github.com/open-telemetry/opentelemetry-dotnet/blob/main/VERSIONING.md#core-components):
  [`1.2.0`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/core-1.2.0)
- Non-core components: [`1.0.0-rc9.2`](https://github.com/open-telemetry/opentelemetry-dotnet/releases/tag/1.0.0-rc9.2)
- `System.Diagnostics.DiagnosticSource`: [`6.0.0`](https://www.nuget.org/packages/System.Diagnostics.DiagnosticSource/6.0.0)

### Added

- Support for .NET Framework 4.6.2 and higher.
- Support for .NET Core 3.1.
- Support for .NET 5.0 and 6.0.
- ASP.NET and ASP.NET Core source instrumentations.
- [GraphQL](https://www.nuget.org/packages/GraphQL/) bytecode instrumentation.
- [Microsoft.Data.SqlClient](https://www.nuget.org/packages/Microsoft.Data.SqlClient)
  and [System.Data.SqlClient](https://www.nuget.org/packages/System.Data.SqlClient)
  source instrumentation.
- OTLP, Jaeger, Zipkin and Console trace exporters.
- Global management using environment variables:
  `OTEL_DOTNET_AUTO_HOME`, `OTEL_DOTNET_AUTO_ENABLED`,
  `OTEL_DOTNET_AUTO_INCLUDE_PROCESSES`, `OTEL_DOTNET_AUTO_EXCLUDE_PROCESSES`,
  `OTEL_DOTNET_AUTO_AZURE_APP_SERVICES`.
- Support for OpenTelemetry resource environment variables:
  `OTEL_RESOURCE_ATTRIBUTES`, `OTEL_SERVICE_NAME`.
- Instrumentation management using environment variables:
  `OTEL_DOTNET_AUTO_INTEGRATIONS_FILE`, `OTEL_DOTNET_AUTO_ENABLED_INSTRUMENTATIONS`,
  `OTEL_DOTNET_AUTO_DISABLED_INSTRUMENTATIONS`,
  `OTEL_DOTNET_AUTO_{0}_ENABLED`,
  `OTEL_DOTNET_AUTO_DOMAIN_NEUTRAL_INSTRUMENTATION`,
  `OTEL_DOTNET_AUTO_CLR_DISABLE_OPTIMIZATIONS`,
  `OTEL_DOTNET_AUTO_CLR_ENABLE_INLINING`,
  `OTEL_DOTNET_AUTO_CLR_ENABLE_NGEN`.
- Support for OpenTelemetry exporter related environment variables:
  `OTEL_TRACES_EXPORTER`,
  `OTEL_EXPORTER_OTLP_PROTOCOL`,
- Customization and plugin capabilities which can be configured
  using the following environment variables:
  `OTEL_DOTNET_AUTO_LOAD_AT_STARTUP`,
  `OTEL_DOTNET_AUTO_ADDITIONAL_SOURCES`,
  `OTEL_DOTNET_AUTO_LEGACY_SOURCES`,
  `OTEL_DOTNET_AUTO_INSTRUMENTATION_PLUGINS`.
- `OTEL_DOTNET_AUTO_HTTP2UNENCRYPTEDSUPPORT_ENABLED` environment variable
  which enables `System.Net.Http.SocketsHttpHandler.Http2UnencryptedSupport`.
  See the [official Microsoft documentation](https://docs.microsoft.com/aspnet/core/grpc/troubleshoot?view=aspnetcore-6.0#call-insecure-grpc-services-with-net-core-client)
  for more details.
