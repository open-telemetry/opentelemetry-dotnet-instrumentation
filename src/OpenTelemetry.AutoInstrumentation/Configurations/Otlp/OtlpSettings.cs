// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Net.Http;
using OpenTelemetry.AutoInstrumentation.Configurations.FileBasedConfiguration;
using OpenTelemetry.AutoInstrumentation.Logging;
using OpenTelemetry.Exporter;

namespace OpenTelemetry.AutoInstrumentation.Configurations.Otlp;

/// <summary>
/// Overrides SDK logic and sets separate values for every signal
/// when more detailed environment variable is set.
/// </summary>
internal class OtlpSettings
{
    private static readonly IOtelLogger Logger = OtelLogging.GetLogger();
    private static readonly Func<HttpClient> DefaultHttpClientFactory = static () => new HttpClient();

    public OtlpSettings(OtlpSignalType signalType, Configuration configuration)
    {
        Protocol = GetExporterOtlpProtocol(signalType, configuration);

        var priorityVar = OtlpSpecConfigDefinitions.GetHeadersEnvVar(signalType);
        Headers = configuration.GetString(priorityVar);

        priorityVar = OtlpSpecConfigDefinitions.GetTimeoutEnvVar(signalType);
        TimeoutMilliseconds = configuration.GetInt32(priorityVar);

        priorityVar = OtlpSpecConfigDefinitions.GetEndpointEnvVar(signalType);
        Endpoint = configuration.GetUri(priorityVar);
    }

    public OtlpSettings(OtlpSignalType signalType, OtlpHttpExporterConfig configuration)
    {
        Protocol = OtlpExportProtocol.HttpProtobuf;

        Compression = GetCompression(configuration.Compression);

        Headers = CombineHeaders(configuration.Headers, configuration.HeadersList);

        TimeoutMilliseconds = configuration.Timeout;

        Endpoint = GetOtlpHttpEndpoint(configuration.Endpoint, signalType);
    }

    public OtlpSettings(OtlpGrpcExporterConfig configuration)
    {
#pragma warning disable CS0618 // OtlpExportProtocol.Grpc is obsolete
        Protocol = OtlpExportProtocol.Grpc;
#pragma warning restore CS0618 // OtlpExportProtocol.Grpc is obsolete

        Compression = GetCompression(configuration.Compression);

        Headers = CombineHeaders(configuration.Headers, configuration.HeadersList);

        TimeoutMilliseconds = configuration.Timeout;

        Endpoint = new Uri(configuration.Endpoint);
    }

    /// <summary>
    /// Gets the OTLP transport protocol. Supported values: Grpc and HttpProtobuf.
    /// </summary>
    public OtlpExportProtocol? Protocol { get; private set; }

    /// <summary>
    /// Gets the optional headers for the connection.
    /// </summary>
    public string? Headers { get; private set; }

    /// <summary>
    /// Gets the max waiting time (in milliseconds) for the backend to
    /// process each batch. Default value: <c>10000</c>.
    /// </summary>
    public int? TimeoutMilliseconds { get; private set; }

    /// <summary>
    /// Gets the target to which the exporter is going to send telemetry.
    /// </summary>
    public Uri? Endpoint { get; private set; }

    /// <summary>
    /// Gets the optional OTLP export compression.
    /// </summary>
    public OtlpExportCompression? Compression { get; private set; }

    public void CopyTo(OtlpExporterOptions options)
    {
        if (Protocol.HasValue)
        {
            options.Protocol = Protocol.Value;
        }

        if (!string.IsNullOrWhiteSpace(Headers))
        {
            options.Headers = Headers;
        }

        if (Endpoint is not null)
        {
            // NOTE! This must be always full path. Endpoint setter is disabling further path handling in SDK side.
            options.Endpoint = Endpoint;
        }

        if (TimeoutMilliseconds.HasValue)
        {
            options.TimeoutMilliseconds = TimeoutMilliseconds.Value;
        }

        if (Compression.HasValue)
        {
            options.Compression = Compression.Value;
        }

        if (Protocol == OtlpExportProtocol.HttpProtobuf)
        {
            // Avoid the SDK's DI-backed IHttpClientFactory fallback, which can resolve
            // services after the application IServiceProvider has been disposed.
            options.HttpClientFactory = DefaultHttpClientFactory;
        }
    }

    private static Uri GetOtlpHttpEndpoint(string? endpoint, OtlpSignalType signalType)
    {
        if (string.IsNullOrWhiteSpace(endpoint))
        {
            endpoint = signalType switch
            {
                OtlpSignalType.Logs => "http://localhost:4318/v1/logs",
                OtlpSignalType.Metrics => "http://localhost:4318/v1/metrics",
                OtlpSignalType.Traces => "http://localhost:4318/v1/traces",
                _ => throw new ArgumentOutOfRangeException(nameof(signalType), "Unknown signal type")
            };
        }

        if (!Uri.TryCreate(endpoint, UriKind.Absolute, out var uri))
        {
            throw new ArgumentException($"Invalid endpoint URI: {endpoint}", nameof(endpoint));
        }

        return uri;
    }

    private static string? CombineHeaders(List<Header>? headers, string? headersList)
    {
        // Keyed by the percent-decoded header name, which is how the SDK compares names, so an
        // entry from .headers replaces the matching .headers_list entry however it was written.
        // The stored value is the entry as the SDK receives it, keeping the original encoding.
        var headerDict = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);

        if (!string.IsNullOrWhiteSpace(headersList))
        {
            var pairs = headersList!.Split([','], StringSplitOptions.RemoveEmptyEntries);
            foreach (var pair in pairs)
            {
                // The list uses the W3C Baggage format, where '=' is a valid value character,
                // so only the first '=' separates the name from the value. The format also allows
                // optional whitespace around the separators, hence the trimming.
                var keyValuePair = pair.Split(['='], 2);
                var name = keyValuePair.Length == 2 ? keyValuePair[0].Trim() : string.Empty;

                if (name.Length == 0)
                {
                    // The entry itself is not logged, it can carry a secret.
                    Logger.Warning("Skipping an OTLP header entry in file-based configuration that is not in the 'key=value' format.");
                    continue;
                }

                // An empty value is kept: a W3C Baggage value is zero or more characters.
                headerDict[Uri.UnescapeDataString(name)] = $"{name}={keyValuePair[1].Trim()}";
            }
        }

        if (headers != null)
        {
            foreach (var header in headers)
            {
                if (!string.IsNullOrWhiteSpace(header?.Name) && !string.IsNullOrWhiteSpace(header?.Value))
                {
                    headerDict[Uri.UnescapeDataString(header!.Name!)] = $"{header!.Name}={header!.Value}";
                }
            }
        }

        return headerDict.Count == 0
            ? null
            : string.Join(",", headerDict.Values);
    }

    private static OtlpExportCompression GetCompression(string? compression)
    {
        if (string.IsNullOrWhiteSpace(compression))
        {
            return OtlpExportCompression.None;
        }

        switch (compression)
        {
            case "gzip":
                return OtlpExportCompression.GZip;
            case "none":
                return OtlpExportCompression.None;
            default:
                Logger.Warning($"Invalid OTLP compression value '{compression}' in file-based configuration. Supported values are 'gzip' and 'none'. Defaulting to 'none'.");
                return OtlpExportCompression.None;
        }
    }

    private static OtlpExportProtocol? GetExporterOtlpProtocol(OtlpSignalType signalType, Configuration configuration)
    {
        // http/protobuf should be default for our purposes. Always set a value to avoid relying on SDK, because the default in SDK is grpc.
        var priorityVar = OtlpSpecConfigDefinitions.GetProtocolEnvVar(signalType);
        var defaultVar = OtlpSpecConfigDefinitions.DefaultProtocolEnvVarName;
        var usedEnvVarName = priorityVar;
        var exporterOtlpProtocol = configuration.GetString(priorityVar);
        if (exporterOtlpProtocol == null)
        {
            exporterOtlpProtocol = configuration.GetString(defaultVar);
            usedEnvVarName = defaultVar;
        }

        if (!string.IsNullOrEmpty(exporterOtlpProtocol))
        {
            switch (exporterOtlpProtocol)
            {
                case "grpc":
#if NETFRAMEWORK
                    Logger.Warning($"OTLP protocol 'grpc' is not supported on .NET Framework in environment variable '{usedEnvVarName}'. Changing to 'http/protobuf' instead.");
                    return OtlpExportProtocol.HttpProtobuf;
#else
                    return OtlpExportProtocol.Grpc;
#endif
                case "http/protobuf":
                    return OtlpExportProtocol.HttpProtobuf;
                default:
                    Logger.Warning($"Invalid OTLP protocol value '{exporterOtlpProtocol}' in environment variable '{usedEnvVarName}'. Supported values are 'grpc' and 'http/protobuf'. Defaulting to 'http/protobuf'.");
                    return OtlpExportProtocol.HttpProtobuf;
            }
        }

        // In case of absent value, it will fall back to default value
        return OtlpExportProtocol.HttpProtobuf;
    }
}
