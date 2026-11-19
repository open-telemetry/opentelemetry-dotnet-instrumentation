// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

#if !NETFRAMEWORK
using System.Security.Cryptography;
using IntegrationTests.Helpers;
using OpenTelemetry.AutoInstrumentation;

namespace IntegrationTests;

public class StartupHookIsolationTests(ITestOutputHelper output) : TestHelper("StartupHookIsolation", output)
{
    [Theory]
    [Trait("Category", "EndToEnd")]
    [InlineData(null)]
    [InlineData("")]
    [InlineData("invalid")]
    [InlineData("{00000000-0000-0000-0000-000000000001}")]
    public void IsolationWhenOpenTelemetryProfilerIsNotConfigured(string? profilerId)
    {
        EnableBytecodeInstrumentation();
        SetEnvironmentVariable("CORECLR_PROFILER", profilerId);
        ConfigureDependenciesWithoutNativeRedirection();

        VerifyApplicationLoadContext(StartupHookConstants.IsolatedAssemblyLoadContextName);
    }

    [Fact]
    [Trait("Category", "EndToEnd")]
    public void IsolationWhenProfilerIdIsMissingAndOptionalRulesAreDisabled()
    {
        EnableBytecodeInstrumentation();
        SetEnvironmentVariable("CORECLR_PROFILER", null);
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_RULE_ENGINE_ENABLED", "false");
        ConfigureDependenciesWithoutNativeRedirection();

        VerifyApplicationLoadContext(StartupHookConstants.IsolatedAssemblyLoadContextName);
    }

    [Theory]
    [Trait("Category", "EndToEnd")]
    [InlineData("{918728DD-259F-4A6A-AC2B-B85E1B658318}")]
    [InlineData("{918728dd-259f-4a6a-ac2b-b85e1b658318}")]
    public void NoIsolationWhenOpenTelemetryProfilerIsConfigured(string profilerId)
    {
        EnableBytecodeInstrumentation();
        SetEnvironmentVariable("CORECLR_PROFILER", profilerId);

        VerifyApplicationLoadContext("Default", nativeProfilerExpected: true);
    }

    [Fact]
    [Trait("Category", "EndToEnd")]
    public void NoIsolationWhenRedirectionIsDisabledAndAnotherProfilerIsConfigured()
    {
        EnableBytecodeInstrumentation();
        SetEnvironmentVariable("CORECLR_PROFILER", "{00000000-0000-0000-0000-000000000001}");
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_REDIRECT_ENABLED", "false");
        ConfigureDependenciesWithoutNativeRedirection();

        VerifyApplicationLoadContext("Default");
    }

    [Theory]
    [Trait("Category", "EndToEnd")]
    [InlineData(false)]
    [InlineData(true)]
    public void NoInstrumentationWhenOpenTelemetryProfilerFailsToLoad(bool failFast)
    {
        using var collector = new MockSpansCollector(Output);
        SetExporter(collector);
        EnableBytecodeInstrumentation();
        // A lowercase CLSID must still undergo attachment validation.
        SetEnvironmentVariable("CORECLR_PROFILER", "{918728dd-259f-4a6a-ac2b-b85e1b658318}");
        SetEnvironmentVariable("CORECLR_PROFILER_PATH", Path.Combine(EnvironmentHelper.GetFalloutBuildOutput(), "missing-profiler"));
        SetEnvironmentVariable("CORECLR_PROFILER_PATH_32", null);
        SetEnvironmentVariable("CORECLR_PROFILER_PATH_64", null);
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_FAIL_FAST_ENABLED", failFast ? "true" : "false");
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_TRACES_ADDITIONAL_SOURCES", "StartupHookIsolation.ActivitySource");

        RunTestApplication(expectedExitCode: 0, assertExitCode: failFast ? Assert.NotEqual : Assert.Equal);

        collector.AssertEmpty();
    }

    [Theory]
    [Trait("Category", "EndToEnd")]
    [InlineData(false)]
    [InlineData(true)]
    public void NoIsolationWhenOpenTelemetryProfilerIsChained(bool useCustomProfilerDirectory)
    {
        var nativeProfilerPath = EnvironmentHelper.GetProfilerPath();
        var proxySourcePath = ProfilerProxyHelper.GetPath();
        var customDirectory = Path.Combine(EnvironmentTools.GetSolutionDirectory(), "test-artifacts", "profiler-proxy", Guid.NewGuid().ToString("N"));
        var customPath = Path.Combine(customDirectory, Path.GetFileName(nativeProfilerPath));
        var proxyDirectory = useCustomProfilerDirectory ? customDirectory : Path.GetDirectoryName(nativeProfilerPath)!;
        var proxyPath = Path.Combine(proxyDirectory, $"profiler-proxy-{Guid.NewGuid():N}{Path.GetExtension(proxySourcePath)}");
        Directory.CreateDirectory(customDirectory);

        try
        {
            if (useCustomProfilerDirectory)
            {
                // Leave an unattached copy under HOME to verify that interop uses the active copy beside the proxy.
                File.Copy(nativeProfilerPath, customPath);
            }

            // The proxy loads the fixed OTel library filename beside itself.
            File.Copy(proxySourcePath, proxyPath);
            EnableBytecodeInstrumentation();
            SetEnvironmentVariable("CORECLR_PROFILER", ProfilerProxyHelper.ProfilerClsId);
            SetEnvironmentVariable("CORECLR_PROFILER_PATH", proxyPath);
            SetEnvironmentVariable("CORECLR_PROFILER_PATH_32", null);
            SetEnvironmentVariable("CORECLR_PROFILER_PATH_64", null);
            // Native assembly redirection must work without the .NET 10 StartupHook-only test workaround.
            SetEnvironmentVariable("DOTNET_ADDITIONAL_DEPS", null);
            SetEnvironmentVariable("DOTNET_SHARED_STORE", null);

            using var collector = new MockSpansCollector(Output);
            SetFileBasedExporter(collector);
            EnableFileBasedConfig("profiler-proxy.yaml");
            collector.Expect("StartupHookIsolation.ActivitySource", span => span.Name == "Default");
            collector.Expect("OpenTelemetry.AutoInstrumentation.NoCode", span => span.Name == "ProfilerProxy.Bytecode");

            var (standardOutput, _, _) = RunTestApplication(new TestSettings { Arguments = "--exit-code 42" }, expectedExitCode: 42);

            Assert.Contains("[ALC] Default", standardOutput, StringComparison.Ordinal);
            AssertMarkers(standardOutput, expected: true);

            collector.AssertExpectations();
        }
        finally
        {
            File.Delete(proxyPath);
            if (useCustomProfilerDirectory)
            {
                File.Delete(customPath);
            }

            Directory.Delete(customDirectory);
        }
    }

    [Fact]
    [Trait("Category", "EndToEnd")]
    public void IsolationWhenLoadedNativeModuleIsNotAttached()
    {
        SetEnvironmentVariable("CORECLR_ENABLE_PROFILING", "0");
        var profilerPath = EnvironmentHelper.GetProfilerPath();
        var directory = Path.Combine(EnvironmentTools.GetSolutionDirectory(), "test-artifacts", "unattached-profiler", Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(directory);
        var modulePath = Path.Combine(directory, Path.GetFileName(profilerPath));
        try
        {
            File.Copy(profilerPath, modulePath);
            VerifyApplicationLoadContext(StartupHookConstants.IsolatedAssemblyLoadContextName, nativeModuleToLoad: modulePath);
        }
        finally
        {
            File.Delete(modulePath);
            Directory.Delete(directory);
        }
    }

    [Fact]
    [Trait("Category", "EndToEnd")]
    public void IsolationRedirectsExitCode_Success()
    {
        // Arrange
        using var collector = new MockSpansCollector(Output);
        SetExporter(collector);
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_TRACES_ADDITIONAL_SOURCES", "StartupHookIsolation.ActivitySource");
        // Test application sends a span with the name of the AssemblyLoadContext where the executing assembly is loaded.
        // This serves as a validation of successful isolation
        collector.Expect("StartupHookIsolation.ActivitySource", span => span.Name == StartupHookConstants.IsolatedAssemblyLoadContextName);

        // Run test application and pass expected exit code and expect that the application exits with the same code.
        // We use random exit code (within expected range [1, 99]) as a validation that isolation do not alter original exit call.
        // The application should not crash as a validation that the entrypoint is not executed twice
        var exitCode = RandomNumberGenerator.GetInt32(1, 100);
        var (standardOutput, _, _) = RunTestApplication(
            new TestSettings { Arguments = $"--exit-code {exitCode}" },
            expectedExitCode: exitCode);

        // Assert
        collector.AssertExpectations();
    }

    [Fact]
    [Trait("Category", "EndToEnd")]
    public void IsolationRedirectsExitCode_Throw()
    {
        // Arrange
        using var collector = new MockSpansCollector(Output);
        SetExporter(collector);
        // make sure Otel spans are flushed even when application throws unhandled exception
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_FLUSH_ON_UNHANDLEDEXCEPTION", "true");
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_TRACES_ADDITIONAL_SOURCES", "StartupHookIsolation.ActivitySource");
        // Test application sends a span with the name of the AssemblyLoadContext where the executing assembly is loaded.
        // This serves as a validation of successful isolation
        collector.Expect("StartupHookIsolation.ActivitySource", span => span.Name == StartupHookConstants.IsolatedAssemblyLoadContextName);

        // Run test application and pass expected exception to be thrown (type and message)
        // and expect the same exception to be thrown as a validation that isolation do not hide the original exception.
        // The application should not crash with another exception that serves as a validation that the entry point is not executed twice
        var (standardOutput, errorOutput, _) = RunTestApplication(
            new TestSettings { Arguments = "--throw --exception-type System.Exception --exception-message \"Expected test exception\"" },
            expectedExitCode: 0,
            assertExitCode: Assert.NotEqual);

        // Assert
        collector.AssertExpectations();
        Assert.Contains("System.Exception: Expected test exception", errorOutput, StringComparison.CurrentCulture);
    }

    [Fact]
    [Trait("Category", "EndToEnd")]
    public void NoIsolationWhenRuleValidationFails_NoFailFast()
    {
        // Arrange
        using var collector = new MockSpansCollector(Output);
        SetExporter(collector);
        // Trigger rule validation failure
        // ApplicationInExcludeListRule will fail when process is excluded
        // Exclude dotnet executable on both Unix and Windows platforms
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_EXCLUDE_PROCESSES", "dotnet,dotnet.exe");
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_TRACES_ADDITIONAL_SOURCES", "StartupHookIsolation.ActivitySource");

        // Run test application normally and expect normal exit code 0 which serves as a validation,
        // that when a rule fails and we don't configure failFast, the isolation do not interfere
        // with normal run and the application runs in Default AssemblyLoadContext.
        // The application should not crash as a validation that the entrypoint is not executed twice
        var (standardOutput, errorOutput, processId) = RunTestApplication(expectedExitCode: 0);

        // Assert
        collector.AssertEmpty();
    }

    [Fact]
    [Trait("Category", "EndToEnd")]
    public void NoIsolationWhenRuleValidationFails_FailFast()
    {
        // Arrange
        using var collector = new MockSpansCollector(Output);
        SetExporter(collector);
        // Trigger rule validation failure
        // ApplicationInExcludeListRule will fail when process is excluded
        // Exclude dotnet executable on both Unix and Windows platforms
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_EXCLUDE_PROCESSES", "dotnet,dotnet.exe");
        // Setup FailFast to make sure isolation respects it
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_FAIL_FAST_ENABLED", "true");
        // make sure Otel spans are flushed even when application throws unhandled exception
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_FLUSH_ON_UNHANDLEDEXCEPTION", "true");
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_TRACES_ADDITIONAL_SOURCES", "StartupHookIsolation.ActivitySource");

        // Run test application normally and expect that it crashes.
        // This serves as a validation that when a rule validation fails and failFast is set to true,
        // the isolation respects the flag and the application exits prematurely
        var (standardOutput, errorOutput, processId) = RunTestApplication(expectedExitCode: 0, assertExitCode: Assert.NotEqual);

        // Assert
        collector.AssertEmpty();
    }

    [Theory]
    [Trait("Category", "EndToEnd")]
    [InlineData(false, true)]
    [InlineData(true, false)]
    [InlineData(false, false)]
    public void NoIsolationWhenProfilerInitializationBypassesOptionalFeatures(bool rulesEnabled, bool redirectionEnabled)
    {
        EnableBytecodeInstrumentation();
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_RULE_ENGINE_ENABLED", rulesEnabled ? "true" : "false");
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_REDIRECT_ENABLED", redirectionEnabled ? "true" : "false");
        if (!redirectionEnabled)
        {
            ConfigureDependenciesWithoutNativeRedirection();
        }

        VerifyApplicationLoadContext("Default", nativeProfilerExpected: true);
    }

    private static void AssertMarkers(string standardOutput, bool expected)
    {
        foreach (var assemblyLabel in new[] { "STARTUPHOOK_MARKER", "INSTRUMENTATION_MARKER" })
        {
            foreach (var label in new[] { assemblyLabel, $"{assemblyLabel}_COPY_0", $"{assemblyLabel}_COPY_1" })
            {
                Assert.Contains($"[{label}] {expected}", standardOutput, StringComparison.Ordinal);
                Assert.Contains($"[{label}_NATIVE_RESOLUTIONS] 0", standardOutput, StringComparison.Ordinal);
            }
        }
    }

    private void ConfigureDependenciesWithoutNativeRedirection()
    {
        if (Environment.Version.Major != 10)
        {
            return;
        }

        // .NET 10 keeps DiagnosticSource in Default ALC. Without native redirection, these tests
        // need the host to select the distribution's version before bootstrap (see issue #4924).
        var generatedDirectory = AdditionalDepsHelper.OutputDirectory;
        SetEnvironmentVariable("DOTNET_ADDITIONAL_DEPS", Path.Combine(generatedDirectory, "AdditionalDeps"));
        SetEnvironmentVariable("DOTNET_SHARED_STORE", Path.Combine(generatedDirectory, "store"));
    }

    private void VerifyApplicationLoadContext(string expectedContext, bool nativeProfilerExpected = false, string? nativeModuleToLoad = null)
    {
        using var collector = new MockSpansCollector(Output);
        SetExporter(collector);
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_TRACES_ADDITIONAL_SOURCES", "StartupHookIsolation.ActivitySource");
        SetEnvironmentVariable("OTEL_DOTNET_AUTO_LOGGER", "console");
        collector.Expect("StartupHookIsolation.ActivitySource", span => span.Name == expectedContext);

        // The test application also detects duplicate entrypoint execution.
        var arguments = nativeModuleToLoad is null ? "--exit-code 42" : $"--exit-code 42 --load-native-module \"{nativeModuleToLoad}\"";
        var (standardOutput, _, _) = RunTestApplication(new TestSettings { Arguments = arguments }, expectedExitCode: 42);

        Assert.Contains($"[ALC] {expectedContext}", standardOutput, StringComparison.Ordinal);
        AssertMarkers(standardOutput, nativeProfilerExpected);

        if (nativeProfilerExpected)
        {
            Assert.Contains("Sending shared CallTarget integration definitions to native library.", standardOutput, StringComparison.Ordinal);
        }
        else
        {
            Assert.DoesNotContain("Sending shared CallTarget integration definitions to native library.", standardOutput, StringComparison.Ordinal);
        }

        collector.AssertExpectations();
    }
}
#endif
