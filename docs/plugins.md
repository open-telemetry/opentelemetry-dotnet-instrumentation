# Plugins

**Status**:
[Experimental](https://github.com/open-telemetry/opentelemetry-specification/blob/main/specification/versioning-and-stability.md).

Plugins extend OpenTelemetry .NET Automatic Instrumentation by customizing SDK
setup, signal options, OpAMP, selective sampling, and continuous profiling.

Set `OTEL_DOTNET_AUTO_PLUGINS` to a colon-separated list of plugin type names,
specified with the
[assembly-qualified name](https://docs.microsoft.com/dotnet/api/system.type.assemblyqualifiedname?view=net-6.0#system-type-assemblyqualifiedname).
This list is colon-separated because type names can contain commas.

Every plugin type is instantiated at most once. A plugin must:

* reference the `OpenTelemetry.AutoInstrumentation.PluginApi` package version
  that matches the OpenTelemetry .NET Automatic Instrumentation version in use;
* be a concrete class with a public parameterless constructor;
* implement `OpenTelemetry.AutoInstrumentation.PluginApi.IPlugin`;
* optionally implement extension interfaces for additional capabilities.

Convention-based plugin methods are no longer discovered. Implementing `IPlugin`
is required for a plugin to function.

## Core lifecycle

All plugins implement `IPlugin`. The two lifecycle methods can use empty
implementations if the plugin only uses other extension points. These lifecycle
methods are called on every configured plugin.

```csharp
using OpenTelemetry.AutoInstrumentation.PluginApi;

public class MyPlugin : IPlugin
{
    public void Initializing()
    {
        // Called when auto instrumentation setup begins.
    }

    public void Initialized()
    {
        // Called after auto instrumentation setup is finalized.
    }
}
```

## Telemetry SDK customization

Implement `ITelemetryPlugin` to customize tracer and meter provider builders,
access built providers, or customize the resource builder.

```csharp
using OpenTelemetry.AutoInstrumentation.PluginApi;
using OpenTelemetry.AutoInstrumentation.PluginApi.Telemetry;
using OpenTelemetry.Metrics;
using OpenTelemetry.Resources;
using OpenTelemetry.Trace;

public class MyTelemetryPlugin : IPlugin, ITelemetryPlugin
{
    public void Initializing()
    {
    }

    public void Initialized()
    {
    }

    public TracerProviderBuilder BeforeConfigureTracerProvider(TracerProviderBuilder builder)
    {
        // Called before automatic instrumentation configures tracing.
        return builder;
    }

    public TracerProviderBuilder AfterConfigureTracerProvider(TracerProviderBuilder builder)
    {
        // Called after automatic instrumentation configures tracing, before Build().
        return builder;
    }

    public void TracerProviderInitialized(TracerProvider tracerProvider)
    {
        // Called after TracerProviderBuilder.Build().
    }

    public MeterProviderBuilder BeforeConfigureMeterProvider(MeterProviderBuilder builder)
    {
        // Called before automatic instrumentation configures metrics.
        return builder;
    }

    public MeterProviderBuilder AfterConfigureMeterProvider(MeterProviderBuilder builder)
    {
        // Called after automatic instrumentation configures metrics, before Build().
        return builder;
    }

    public void MeterProviderInitialized(MeterProvider meterProvider)
    {
        // Called after MeterProviderBuilder.Build().
    }

    public ResourceBuilder ConfigureResource(ResourceBuilder builder)
    {
        // Common resource customization for traces, metrics, and logs.
        return builder;
    }
}
```

`BeforeConfigureTracerProvider`, `AfterConfigureTracerProvider`,
`BeforeConfigureMeterProvider`, `AfterConfigureMeterProvider`, and
`ConfigureResource` return the builder that automatic instrumentation continues
to use. Only the first configured plugin implementing `ITelemetryPlugin` is used
for these builder-returning and resource-returning hooks.

`TracerProviderInitialized` and `MeterProviderInitialized` are called on every
configured plugin implementing `ITelemetryPlugin`.

Implement `ILoggerProviderPlugin` to access the logger providers.

```csharp
using OpenTelemetry.AutoInstrumentation.PluginApi;
using OpenTelemetry.AutoInstrumentation.PluginApi.Telemetry;
using OpenTelemetry.Logs;

public class MyLoggerProviderPlugin : IPlugin, ILoggerProviderPlugin
{
    public void Initializing()
    {
    }

    public void Initialized()
    {
    }

    public void LoggerProviderInitialized(LoggerProvider loggerProvider)
    {
        // Store the provider and use it later, for example to call ForceFlush.
    }
}
```

`LoggerProviderInitialized` is called on every configured plugin implementing
`ILoggerProviderPlugin`, once for each logger provider built by automatic
instrumentation:

* the provider shared by the log bridges, built when a bridge is first used;
* on .NET, one for each `ILoggingBuilder` configured by automatic
  instrumentation, built when the application's service provider first needs
  it.

Both can happen after `IPlugin.Initialized`, on any thread. For
`ILoggingBuilder`, the callback runs while the provider is still being built:
it has no processors yet, so calling `ForceFlush` or configuring it in the
callback has no effect. Store the provider and use it later. If the build
fails, the provider is disposed. The callback must return promptly and must
not resolve services. A provider can be disposed by the application while the
plugin still holds it. Exceptions thrown by `LoggerProviderInitialized` are
logged and do not stop other plugins from being called.

## Signal options customization

Implement the generic options interfaces for each supported options type that
the plugin needs to configure:

* `IConfigureTracesOptions<TOptions>`
* `IConfigureMetricsOptions<TOptions>`
* `IConfigureLogsOptions<TOptions>`

The generic `TOptions` type must match one of the supported options types listed
below. All configured plugins implementing a matching options interface are
called in configuration order.

```csharp
using OpenTelemetry.AutoInstrumentation.PluginApi;
using OpenTelemetry.AutoInstrumentation.PluginApi.Telemetry;
using OpenTelemetry.Exporter;
using OpenTelemetry.Instrumentation.Http;
using OpenTelemetry.Logs;

public class MyOptionsPlugin : IPlugin,
    IConfigureTracesOptions<HttpClientTraceInstrumentationOptions>,
    IConfigureMetricsOptions<OtlpExporterOptions>,
    IConfigureLogsOptions<OpenTelemetryLoggerOptions>
{
    public void Initializing()
    {
    }

    public void Initialized()
    {
    }

    public void ConfigureTracesOptions(HttpClientTraceInstrumentationOptions options)
    {
        // Configure HTTP client trace instrumentation options.
    }

    public void ConfigureMetricsOptions(OtlpExporterOptions options)
    {
        // Configure OTLP metrics exporter options.
    }

    public void ConfigureLogsOptions(OpenTelemetryLoggerOptions options)
    {
        // Configure OpenTelemetry logger options.
    }
}
```

> [!NOTE]
> Automatic Instrumentation can configure particular properties before calling
> `Configure{Signal}Options`. It is the plugin's responsibility to not override
> this behavior.
> Example:
> `OpenTelemetry.Instrumentation.Http.HttpClientTraceInstrumentationOptions.EnrichWithHttpWebRequest`
> is conditionally set by this project.

## OpAMP

Implement `IOpAmpPlugin` to customize the OpAMP client and observe its
lifecycle.
The first configured plugin implementing `IOpAmpPlugin` controls OpAMP. Others
still participate through their other plugin interfaces. For file-based
configuration, `plugins` entries precede `plugins_list`; otherwise configured
list order applies.

> [!NOTE]
> The OpAMP client is owned by automatic instrumentation. Plugins receive a
> restricted client interface and cannot start, stop, or dispose the client.
> Unsupported capabilities are not advertised.

```csharp
using OpenTelemetry.AutoInstrumentation.PluginApi;
using OpenTelemetry.AutoInstrumentation.PluginApi.OpAmp;
using OpenTelemetry.OpAmp.Client.Settings;

public class MyOpAmpPlugin : IPlugin, IOpAmpPlugin
{
    private IOpAmpClient? _client;

    public void Initializing()
    {
    }

    public void Initialized()
    {
    }

    public void ConfigureOpAmpOptions(OpAmpClientSettings settings)
    {
        // Configure settings before client creation.
    }

    public void ConfigureOpAmpClient(IOpAmpClient client)
    {
        // Subscribe to messages here.
        _client = client;
    }

    public void AfterOpAmpClientStarted()
    {
        // Publish initial reporting state and issue enabled reporting notifications here.
        // Connectivity is not guaranteed.
    }

    public void BeforeOpAmpClientStopped()
    {
        // Release resources and unsubscribe here.
    }
}
```

Initialization invokes `ConfigureOpAmpOptions`, `ConfigureOpAmpClient`, ordinary
`IPlugin.Initialized` callbacks, and client startup in that order. Subscribe in
`ConfigureOpAmpClient` to receive messages from the initial server response.
Client startup is asynchronous.

`AfterOpAmpClientStarted` means the client start operation completed; it does not
guarantee connectivity or initial-message delivery. It is skipped if startup
throws, is cancelled, or loses a race with shutdown. When invoked, it completes
before `BeforeOpAmpClientStopped` begins.

`BeforeOpAmpClientStopped` may run without `AfterOpAmpClientStarted`. Release
resources and unsubscribe there, including resources acquired before
`ConfigureOpAmpClient` throws. Lifecycle callbacks must return promptly and
tolerate client disposal during forced shutdown.

OpAMP requests do not produce application spans. Listener callbacks must return
promptly. A blocking listener can delay other listeners and subsequent OpAMP
message processing. Hand off lengthy work and return from the callback promptly.

The default HTTP and WebSocket clients do not follow redirects. To enable them,
set `settings.AllowRedirects = true` in `ConfigureOpAmpOptions`. This setting
does not apply to clients returned by `HttpClientFactory` or
`ClientWebSocketFactory`, which control their own redirect behavior. WebSocket
redirects cannot be disabled on .NET Framework.

Use `settings.MaxPendingMessageBytes` in `ConfigureOpAmpOptions` to limit the
aggregate size of pending custom messages, including state reports queued with
them. This replaces the upstream `MaxPendingCustomMessageBytes` property. The
automatic instrumentation environment variable
`OTEL_DOTNET_AUTO_OPAMP_MAX_PENDING_CUSTOM_MESSAGE_BYTES` and YAML field
`max_pending_custom_message_bytes` retain their names and configure this limit.

OpAMP plugin-state reports are scheduled asynchronously. Repeated server requests
for full state are coalesced, ensuring at least five seconds between consecutive
server-requested full-state sends. Plugin notifications are scheduled independently
and are not subject to this interval.

### Remote configuration status reporting

The selected OpAMP plugin can implement `IProvideRemoteConfigStatus` and set
`settings.RemoteConfiguration.ReportsRemoteConfigStatus = true` in
`ConfigureOpAmpOptions`. Reporting requires both the provider and this explicit
opt-in. To receive remote configuration offers, separately set
`settings.RemoteConfiguration.AcceptsRemoteConfig = true` and subscribe to
`RemoteConfigMessage` in `ConfigureOpAmpClient`. Both settings default to `false`.
The plugin owns configuration processing and application.

Implement `GetRemoteConfigStatus()` to return a `RemoteConfigStatusReport` with
the received configuration hash, its application status, and an optional error
message for a failed application. The getter can run before any configuration
offer arrives or before application finishes. Return `null` when no status is
available; that omits the status from the report. While applying a received
configuration, return `RemoteConfigStatusCode.Applying` with its hash.

If a status is already available, call `client.NotifyRemoteConfigStatusChanged()`
from `AfterOpAmpClientStarted` after publishing it. Otherwise, call when the first
status becomes available and whenever it later changes.
Status reporting continues if the server stops offering remote configuration.
The getter may be called while a reporting notification is in progress and must
return promptly. Publish status safely across threads and provide a stable
snapshot, including its hash buffer. Do not issue reporting notifications or
synchronously wait for OpAMP callbacks from the getter. Reads may overlap plugin
lifecycle callbacks, including cleanup.

Repeated notifications can resend unchanged status. The provider may be queried
independently of change notifications, including when responding to a full-state
request. Getter and reporting failures are logged; later notifications or server
requests can retry. A failed getter omits status from a full-state response while
other state is still reported.
Returning from a notification does not confirm delivery to the server. Do not rely
on delivery during shutdown.

### Effective configuration reporting

The selected OpAMP plugin can implement `IProvideEffectiveConfig` and set
`settings.EffectiveConfigurationReporting.EnableReporting = true` in
`ConfigureOpAmpOptions`. Reporting is disabled when the selected plugin does not
provide this interface or does not enable the setting.

Implement `GetEffectiveConfig()` to return the complete current configuration as
an `IReadOnlyCollection<EffectiveConfigFile>`. File names must be unique.
An empty collection reports an empty configuration. Contents are transmitted
without redaction, so the plugin is responsible for removing sensitive values.

Retain the client passed to `ConfigureOpAmpClient`. From
`AfterOpAmpClientStarted`, call `client.NotifyEffectiveConfigChanged()` after
publishing the initial effective configuration and whenever it later changes.
Repeated notifications can resend unchanged configuration.

Notifications remain pending while effective configuration reporting is unavailable
and may be coalesced. The provider may also be queried independently for a
server-requested full-state report.

`GetEffectiveConfig()` must be read-only and return promptly. It must tolerate
concurrent configuration updates and plugin lifecycle callbacks, including
cleanup. Publish configuration safely across threads and return a stable snapshot,
including its buffers, that remains valid after the getter returns. Do not issue
reporting notifications or synchronously wait for OpAMP callbacks from the getter.

Reporting requires server support. Getter and reporting failures are logged;
a later notification or server request can attempt reporting again.
If configuration retrieval fails during a full-state request, the other
available state is still reported. Effective configuration is omitted;
this does not report an empty configuration.

## Selective sampling

Implement `ISelectiveSamplerPlugin` to provide selective sampling configuration.
Only the first configured plugin implementing `ISelectiveSamplerPlugin` is used.

```csharp
using System;
using OpenTelemetry.AutoInstrumentation.PluginApi;
using OpenTelemetry.AutoInstrumentation.PluginApi.SelectiveSampling;

public class MySelectiveSamplerPlugin : IPlugin, ISelectiveSamplerPlugin
{
    public void Initializing()
    {
    }

    public void Initialized()
    {
    }

    public SelectiveSamplerConfiguration? GetFirstSelectiveSamplingConfiguration()
    {
        return new SelectiveSamplerConfiguration
        {
            SamplingInterval = 200,
            ExportInterval = TimeSpan.FromMilliseconds(50),
            ExportTimeout = TimeSpan.FromSeconds(5),
            Exporter = new MySelectiveSamplerExporter()
        };
    }
}
```

`Exporter` must implement `ISelectiveSamplerExporter`.

Each native selective batch starts with opcode `0x0A`, a 32-bit format version
(`1`), and a 32-bit selective sampling interval in milliseconds, all integers
in big-endian order. Sample records follow, ending
with opcode `0x0B`. A returned buffer can contain several batches with different
intervals. Exporters must use each batch's interval for its snapshot samples.

When CPU and selective sampling coincide, one stack capture produces both a full
CPU batch and a separate selected-thread batch. All snapshot samples are
delivered through `ExportSelectedThreadSamples`, independently of CPU buffer
back pressure.

## Continuous profiling

Implement `IContinuousProfilerPlugin` to provide continuous profiler
configuration. Only the first configured plugin implementing
`IContinuousProfilerPlugin` is used. If no plugin provides a configuration, the
default continuous profiler configuration is used.

```csharp
using System;
using OpenTelemetry.AutoInstrumentation.PluginApi;
using OpenTelemetry.AutoInstrumentation.PluginApi.ContinuousProfiling;

public class MyContinuousProfilerPlugin : IPlugin, IContinuousProfilerPlugin
{
    public void Initializing()
    {
    }

    public void Initialized()
    {
    }

    public ContinuousProfilerConfiguration GetFirstContinuousProfilerConfiguration()
    {
        return new ContinuousProfilerConfiguration
        {
            ThreadSamplingEnabled = true,
            ThreadSamplingInterval = 1000,
            AllocationSamplingEnabled = false,
            MaxMemorySamplesPerMinute = 200,
            ExportInterval = TimeSpan.FromMilliseconds(500),
            ExportTimeout = TimeSpan.FromSeconds(5),
            Exporter = new MyContinuousProfilerExporter()
        };
    }
}
```

`Exporter` must implement `IContinuousProfilerExporter`.
Its `ExportThreadSamples(byte[], int, uint, CancellationToken)` method receives
the CPU sampling interval in milliseconds for each native batch. Use that
interval to set the exported profile period. Existing exporters must update
their `ExportThreadSamples` implementation to accept the interval.

Native CPU batches start with opcode `0x01`, a 32-bit format version (`2`),
and a 64-bit capture timestamp in milliseconds, all in big-endian order.
The header is followed by thread samples with their span contexts and stacks.
The separate `samplingInterval` argument describes the CPU profile period.
CPU batches contain no selective sampling metadata. Exporters obtain snapshot
samples and their selective sampling interval from `ExportSelectedThreadSamples`.
When both outputs reuse one stack capture, their timestamps match. Creating
snapshot copies from CPU batches would duplicate the separately delivered
selective samples.

An exporter and a nonzero CPU interval or allocation limit prepare the
corresponding managed handler even when its `Enabled` setting is false. Native
sampling remains disabled until a runtime configuration enables that feature.

## Supported Options

### Tracing

| Options type                                                                              | NuGet package                                     | NuGet version |
|-------------------------------------------------------------------------------------------|---------------------------------------------------|---------------|
| OpenTelemetry.Exporter.ConsoleExporterOptions                                             | OpenTelemetry.Exporter.Console                    | 1.21.0        |
| OpenTelemetry.Exporter.ZipkinExporterOptions  **Deprecated**                              | OpenTelemetry.Exporter.Zipkin                     | 1.21.0        |
| OpenTelemetry.Exporter.OtlpExporterOptions                                                | OpenTelemetry.Exporter.OpenTelemetryProtocol      | 1.21.0        |
| OpenTelemetry.Instrumentation.AspNet.AspNetTraceInstrumentationOptions                    | OpenTelemetry.Instrumentation.AspNet              | 1.21.0        |
| OpenTelemetry.Instrumentation.AspNetCore.AspNetCoreTraceInstrumentationOptions            | OpenTelemetry.Instrumentation.AspNetCore          | 1.21.0        |
| OpenTelemetry.Instrumentation.EntityFrameworkCore.EntityFrameworkInstrumentationOptions   | OpenTelemetry.Instrumentation.EntityFrameworkCore | 1.21.0-beta.2 |
| OpenTelemetry.Instrumentation.GrpcNetClient.GrpcClientTraceInstrumentationOptions         | OpenTelemetry.Instrumentation.GrpcNetClient       | 1.21.0-beta.1 |
| OpenTelemetry.Instrumentation.Http.HttpClientTraceInstrumentationOptions                  | OpenTelemetry.Instrumentation.Http                | 1.21.0        |
| OpenTelemetry.Instrumentation.Quartz.QuartzInstrumentationOptions                         | OpenTelemetry.Instrumentation.Quartz              | 1.21.0-beta.1 |
| OpenTelemetry.Instrumentation.SqlClient.SqlClientTraceInstrumentationOptions              | OpenTelemetry.Instrumentation.SqlClient           | 1.21.0        |
| OpenTelemetry.Instrumentation.StackExchangeRedis.StackExchangeRedisInstrumentationOptions | OpenTelemetry.Instrumentation.StackExchangeRedis  | 1.21.0-beta.1 |
| OpenTelemetry.Instrumentation.Wcf.WcfInstrumentationOptions                               | OpenTelemetry.Instrumentation.Wcf                 | 1.21.0-beta.2 |

### Metrics

| Options type                                                             | NuGet package                                  | NuGet version |
|--------------------------------------------------------------------------|------------------------------------------------|---------------|
| OpenTelemetry.Metrics.MetricReaderOptions                                | OpenTelemetry                                  | 1.21.0        |
| OpenTelemetry.Exporter.ConsoleExporterOptions                            | OpenTelemetry.Exporter.Console                 | 1.21.0        |
| OpenTelemetry.Exporter.PrometheusExporterOptions                         | OpenTelemetry.Exporter.Prometheus.HttpListener | 1.21.0-beta.1 |
| OpenTelemetry.Exporter.OtlpExporterOptions                               | OpenTelemetry.Exporter.OpenTelemetryProtocol   | 1.21.0        |
| OpenTelemetry.Instrumentation.AspNet.AspNetMetricsInstrumentationOptions | OpenTelemetry.Instrumentation.AspNet           | 1.21.0        |

### Logs

| Options type                                  | NuGet package                                | NuGet version |
|-----------------------------------------------|----------------------------------------------|---------------|
| OpenTelemetry.Logs.OpenTelemetryLoggerOptions | OpenTelemetry                                | 1.21.0        |
| OpenTelemetry.Exporter.ConsoleExporterOptions | OpenTelemetry.Exporter.Console               | 1.21.0        |
| OpenTelemetry.Exporter.OtlpExporterOptions    | OpenTelemetry.Exporter.OpenTelemetryProtocol | 1.21.0        |

### OpAMP

| Settings type                                           | NuGet package              | NuGet version  |
|---------------------------------------------------------|----------------------------|----------------|
| OpenTelemetry.OpAmp.Client.Settings.OpAmpClientSettings | OpenTelemetry.OpAmp.Client | 0.11.0-alpha.1 |

## Requirements

* The plugin must use the same `OpenTelemetry.AutoInstrumentation.PluginApi`
  version as OpenTelemetry .NET Automatic Instrumentation.
* The plugin must use the same `OpenTelemetry` version as OpenTelemetry .NET
  Automatic Instrumentation.
* The plugin must use the same options versions as OpenTelemetry .NET Automatic
  Instrumentation (found in the table above).
