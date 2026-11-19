// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Reflection;
using System.Runtime.CompilerServices;

namespace OpenTelemetry.AutoInstrumentation.Tests;

public class NativeProfilerHelperTests
{
    [Fact]
    public void UninitializedMarkerReturnsFalse()
    {
        var type = typeof(Instrumentation).Assembly.GetType("OpenTelemetry.AutoInstrumentation.Util.NativeProfilerHelper");
        Assert.NotNull(type);
        RuntimeHelpers.RunClassConstructor(type.TypeHandle);
        var method = type.GetMethod("IsProfilerInitialized", BindingFlags.Public | BindingFlags.Static);
        Assert.NotNull(method);
        Assert.Equal(MethodImplAttributes.NoInlining, method.MethodImplementationFlags & MethodImplAttributes.NoInlining);
        RuntimeHelpers.PrepareMethod(method.MethodHandle);
        Assert.False((bool)method.Invoke(null, null)!);
    }
}
