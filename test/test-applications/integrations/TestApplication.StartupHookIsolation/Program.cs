// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Diagnostics;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Runtime.Loader;
using TestApplication.Shared;
using TestApplication.StartupHookIsolation;

// Args: [--exit-code <int>] [--throw --exception-type <type> --exception-message <message>]
// Modes:
//   --exit-code - returns the provided exit code
//   --throw     - throws an exception of the provided exceptionType with the provided exceptionMessage
// This application is doing the following:
//  1. Sends a span with the name of the AssemblyLoadContext where the executing assembly is loaded
//  2. Checks that the Main entrypoint is not running twice by using a process-wide environment variable as a marker
//  3. Exits:
//      3.1. Throws the provided exception, or
//      3.2. With the provided exit code within range [1,99], or
//      3.3. With 0 if application is running in Default ALC or 999 otherwise

var exit = ArgumentHelper.GetArgument(args, "--exit-code", string.Empty);
var shouldThrow = ArgumentHelper.HasArgument(args, "--throw");
var exceptionType = ArgumentHelper.GetArgument(args, "--exception-type", string.Empty);
var exceptionMessage = ArgumentHelper.GetArgument(args, "--exception-message", string.Empty);

// 1. Sends a span with the name of the AssemblyLoadContext where the executing assembly is loaded
var currentAlc = AssemblyLoadContext.GetLoadContext(Assembly.GetExecutingAssembly())!;
Console.WriteLine($"[ALC] {currentAlc.Name}");

// Loading a native image without CLR initialization must never change the managed marker.
var nativeModuleToLoad = ArgumentHelper.GetArgument(args, "--load-native-module", string.Empty);
var nativeHandle = string.IsNullOrEmpty(nativeModuleToLoad) ? 0 : NativeLibrary.Load(nativeModuleToLoad);
try
{
    foreach (var (assemblyName, label) in new[]
    {
        ("OpenTelemetry.AutoInstrumentation.StartupHook", "STARTUPHOOK_MARKER"),
        ("OpenTelemetry.AutoInstrumentation", "INSTRUMENTATION_MARKER")
    })
    {
        var assembly = currentAlc.Assemblies.SingleOrDefault(candidate => candidate.GetName().Name == assemblyName);
        if (assembly is null)
        {
            // Failed bootstrap intentionally leaves the managed instrumentation unloaded.
            continue;
        }

        CheckMarker(assembly, label);
        // Every module instance must be patched, even in additional collectible ALCs.
        for (var i = 0; i < 2; i++)
        {
            var context = new AssemblyLoadContext($"{label}Copy{i}", isCollectible: true);
            try
            {
                CheckMarker(context.LoadFromAssemblyPath(assembly.Location), $"{label}_COPY_{i}");
            }
            finally
            {
                context.Unload();
            }
        }
    }
}
finally
{
    if (nativeHandle != 0)
    {
        NativeLibrary.Free(nativeHandle);
    }
}

static void CheckMarker(Assembly startupHook, string label)
{
    var profilerResolutions = 0;
    NativeLibrary.SetDllImportResolver(startupHook, (_, _, _) =>
    {
        profilerResolutions++;
        return 0;
    });
    var helper = startupHook.GetType("OpenTelemetry.AutoInstrumentation.Util.NativeProfilerHelper", throwOnError: true)!;
    var marker = helper.GetMethod("IsProfilerInitialized", BindingFlags.Public | BindingFlags.Static)!;
    var initialized = (bool)marker.Invoke(null, null)!;
    Console.WriteLine($"[{label}] {initialized}");
    Console.WriteLine($"[{label}_NATIVE_RESOLUTIONS] {profilerResolutions}");
    if (profilerResolutions != 0)
    {
        throw new InvalidOperationException("The initialization marker attempted native library resolution.");
    }
}

using var activitySource = new ActivitySource("StartupHookIsolation.ActivitySource");
using var activity = activitySource.StartActivity(currentAlc.Name!);
BytecodeProbe.Run();

// 2. Checks that the Main entrypoint is not running twice by using a process-wide environment variable as a marker
const string EnvVarName = "TEST_ENTRYPOINT_CALLED";
if (Environment.GetEnvironmentVariable(EnvVarName) is not null)
{
    throw new InvalidOperationException("FAIL: Double execution detected!");
}

Console.WriteLine($"[FIRST_EXECUTION] Setup environment variable {EnvVarName}");
Environment.SetEnvironmentVariable(EnvVarName, "true");

// 3. Exits:
// 3.1. Throws the provided exception
if (shouldThrow)
{
    if (string.IsNullOrEmpty(exceptionType) || string.IsNullOrEmpty(exceptionMessage))
    {
        throw new ArgumentException("Throw mode requires --exception-type and --exception-message.");
    }

    Console.WriteLine($"[MODE] Throw mode - will throw {exceptionType} with message: \"{exceptionMessage}\"");
    throw (Exception)Activator.CreateInstance(Type.GetType(exceptionType)!, [exceptionMessage])!;
}

// 3.2. With the provided exit code within range [1,99]
if (int.TryParse(exit, out var exitCode))
{
    // double check the custom exit code is within expected range to avoid accidental exits with special code (0, 999)
    if (exitCode is not > 0 or not < 100)
    {
        throw new ArgumentException($"Exit Code should be within range [1, 99]: {exitCode}");
    }

    Console.WriteLine($"[MODE] Success mode - will return exit code {exitCode}");
    return exitCode;
}

// 3.3. With 0 if application is running in Default ALC or 999 otherwise
return currentAlc == AssemblyLoadContext.Default ? 0 : 999;
