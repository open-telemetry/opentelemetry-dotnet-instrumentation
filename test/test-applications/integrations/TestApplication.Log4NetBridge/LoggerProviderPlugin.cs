// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using OpenTelemetry.AutoInstrumentation.PluginApi;
using OpenTelemetry.AutoInstrumentation.PluginApi.Telemetry;
using OpenTelemetry.Logs;

namespace TestApplication.Log4NetBridge;

#pragma warning disable CA1515 // Consider making public types internal. Needed for AutoInstrumentation plugin loading.
public class LoggerProviderPlugin : IPlugin, ILoggerProviderPlugin
#pragma warning restore CA1515 // Consider making public types internal. Needed for AutoInstrumentation plugin loading.
{
    public static LoggerProvider? LoggerProvider { get; private set; }

    public void Initializing()
    {
    }

    public void Initialized()
    {
    }

    public void CaptureLoggerProvider(LoggerProvider loggerProvider)
    {
        LoggerProvider = loggerProvider;
        Console.WriteLine($"{nameof(LoggerProviderPlugin)}.{nameof(CaptureLoggerProvider)}() invoked.");
    }
}
