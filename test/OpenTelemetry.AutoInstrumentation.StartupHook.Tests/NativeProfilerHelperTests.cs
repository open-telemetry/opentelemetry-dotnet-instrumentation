// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Runtime.Loader;
using OpenTelemetry.AutoInstrumentation.Util;

namespace OpenTelemetry.AutoInstrumentation.StartupHook.Tests;

public class NativeProfilerHelperTests
{
    [Fact]
    public void UninitializedMarkerDoesNotResolveNativeLibraries()
    {
        // A separate assembly instance keeps the resolver local to this test.
        var context = new AssemblyLoadContext(nameof(UninitializedMarkerDoesNotResolveNativeLibraries), isCollectible: true);
        try
        {
            var assembly = context.LoadFromAssemblyPath(typeof(NativeProfilerHelper).Assembly.Location);
            var profilerResolutions = 0;
            NativeLibrary.SetDllImportResolver(assembly, (name, _, _) =>
            {
                if (name.StartsWith("OpenTelemetry.AutoInstrumentation.Native", StringComparison.Ordinal))
                {
                    profilerResolutions++;
                }

                return (nint)0;
            });

            var type = assembly.GetType(typeof(NativeProfilerHelper).FullName!, throwOnError: true)!;
            RuntimeHelpers.RunClassConstructor(type.TypeHandle);
            Assert.Equal(0, profilerResolutions);
            var method = type.GetMethod("IsProfilerInitialized", BindingFlags.Public | BindingFlags.Static);
            Assert.NotNull(method);
            RuntimeHelpers.PrepareMethod(method.MethodHandle);
            Assert.Equal(0, profilerResolutions);
            Assert.False((bool)method.Invoke(null, null)!);
            Assert.Equal(0, profilerResolutions);
        }
        finally
        {
            context.Unload();
        }
    }
}
