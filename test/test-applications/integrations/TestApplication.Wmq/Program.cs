// Copyright The OpenTelemetry Authors
// SPDX-License-Identifier: Apache-2.0

using System.Collections;
using System.Globalization;
using IBM.WMQ;
using TestApplication.Shared;

namespace TestApplication.Wmq;

internal static class Program
{
    private const string QueueManagerName = "QM1";
    private const string ChannelName = "DEV.APP.SVRCONN";
    private const string UserId = "app";
    private const string Password = "passw0rd";
    private const int WaitIntervalMilliseconds = 10_000;

    public static int Main(string[] args)
    {
        ConsoleHelper.WriteSplashScreen(args);

        var port = int.Parse(ArgumentHelper.GetRequiredArgument(args, "--wmq"), CultureInfo.InvariantCulture);
        var queueName = ArgumentHelper.GetRequiredArgument(args, "--queue");
        var put1QueueName = ArgumentHelper.GetRequiredArgument(args, "--put1-queue");

        var properties = new Hashtable
        {
            { MQC.TRANSPORT_PROPERTY, MQC.TRANSPORT_MQSERIES_MANAGED },
            { MQC.HOST_NAME_PROPERTY, "localhost" },
            { MQC.PORT_PROPERTY, port },
            { MQC.CHANNEL_PROPERTY, ChannelName },
            { MQC.USER_ID_PROPERTY, UserId },
            { MQC.PASSWORD_PROPERTY, Password }
        };

        using var queueManager = ConnectWithRetry(properties);

        // MQQueue.Put and MQQueue.Get.
        if (!PutAndGet(queueManager, queueName, "queue-message"))
        {
            return 1;
        }

        // MQQueueManager.Put (MQPUT1) and MQQueue.Get.
        var message = new MQMessage();
        message.WriteString("put1-message");
        queueManager.Put(put1QueueName, message);

        return Get(queueManager, put1QueueName, "put1-message") ? 0 : 1;
    }

    private static bool PutAndGet(MQQueueManager queueManager, string queueName, string text)
    {
        using (var queue = queueManager.AccessQueue(queueName, MQC.MQOO_OUTPUT + MQC.MQOO_FAIL_IF_QUIESCING))
        {
            var message = new MQMessage();
            message.WriteString(text);
            queue.Put(message);
        }

        return Get(queueManager, queueName, text);
    }

    private static bool Get(MQQueueManager queueManager, string queueName, string expectedText)
    {
        using var queue = queueManager.AccessQueue(queueName, MQC.MQOO_INPUT_AS_Q_DEF + MQC.MQOO_FAIL_IF_QUIESCING);
        var received = new MQMessage();
        queue.Get(received, new MQGetMessageOptions { Options = MQC.MQGMO_WAIT + MQC.MQGMO_FAIL_IF_QUIESCING, WaitInterval = WaitIntervalMilliseconds });

        if (received.ReadString(received.MessageLength) != expectedText)
        {
            Console.WriteLine($"Get from {queueName} did not return the expected message.");
            return false;
        }

        Console.WriteLine($"Get from {queueName} completed.");
        return true;
    }

    /// <summary>
    /// The container's TCP listener port opens before the queue manager has finished starting,
    /// so the first few connection attempts can fail even though the port is reachable.
    /// </summary>
    private static MQQueueManager ConnectWithRetry(Hashtable properties)
    {
        const int maxAttempts = 30;

        for (var attempt = 1; attempt <= maxAttempts; attempt++)
        {
            try
            {
                return new MQQueueManager(QueueManagerName, properties);
            }
            catch (MQException ex) when (attempt < maxAttempts)
            {
                Console.WriteLine($"Connect attempt {attempt}/{maxAttempts} failed: {ex.Message}. Retrying...");
                Thread.Sleep(TimeSpan.FromSeconds(2));
            }
        }

        return new MQQueueManager(QueueManagerName, properties);
    }
}
