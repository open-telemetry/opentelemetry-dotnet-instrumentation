// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Diagnostics;
using System.Runtime.ExceptionServices;
using OpenTelemetry.AutoInstrumentation.CallTarget;
using OpenTelemetry.AutoInstrumentation.Instrumentations.RabbitMqLegacy.DuckTypes;
using OpenTelemetry.AutoInstrumentation.Instrumentations.RabbitMqLegacy.Integrations;

namespace OpenTelemetry.AutoInstrumentation.Tests;

public class RabbitMqInstrumentationTests
{
    [Fact]
    public void BasicGetStartsActivityWithoutFirstChanceArgumentExceptions()
    {
        using var listener = new ActivityListener
        {
            ShouldListenTo = static source => source.Name == "OpenTelemetry.AutoInstrumentation.RabbitMq",
            Sample = static (ref ActivityCreationOptions<ActivityContext> _) => ActivitySamplingResult.PropagationData
        };
        ActivitySource.AddActivityListener(listener);

        var threadId = Environment.CurrentManagedThreadId;
        var exceptions = new List<ArgumentException>();
        EventHandler<FirstChanceExceptionEventArgs> onFirstChanceException = (_, args) =>
        {
            if (Environment.CurrentManagedThreadId == threadId && args.Exception is ArgumentException exception)
            {
                exceptions.Add(exception);
            }
        };

        var appDomain = AppDomain.CurrentDomain;
        var model = new TestModel();
        CallTargetState state;
        appDomain.FirstChanceException += onFirstChanceException;
        try
        {
            state = ModelBaseBasicGetIntegration.OnMethodBegin(model, "test-queue", autoAck: true);
        }
        finally
        {
            appDomain.FirstChanceException -= onFirstChanceException;
        }

        using var activity = state.Activity;
        Assert.NotNull(activity);
        Assert.Empty(exceptions);
    }

    private sealed class TestModel : IModelBase
    {
        public ISession? Session => null;
    }
}
