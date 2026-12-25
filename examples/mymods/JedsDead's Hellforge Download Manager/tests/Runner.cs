using System.Reflection;

namespace HellForgeDownloadManager.Tests;

[AttributeUsage(AttributeTargets.Method)]
public sealed class TestAttribute : Attribute;

public sealed class CheckFailed(string message) : Exception(message);

static class Check
{
    public static void That(bool good, string what) { if (!good) throw new CheckFailed(what); }
    public static void Equal<T>(T expected, T actual, string what = "")
    {
        if (!EqualityComparer<T>.Default.Equals(expected, actual)) throw new CheckFailed($"{what}: expected <{expected}>, got <{actual}>");
    }
    public static async Task<T> Throws<T>(Func<Task> act) where T : Exception
    {
        try { await act(); }
        catch (T error) { return error; }
        throw new CheckFailed($"expected {typeof(T).Name}");
    }
}

// Runs every [Test], or those whose name contains the first argument.
static class Runner
{
    static async Task<int> Main(string[] args)
    {
        var tests = typeof(Runner).Assembly.GetTypes().SelectMany(t => t.GetMethods(BindingFlags.Static | BindingFlags.Public))
            .Where(m => m.GetCustomAttribute<TestAttribute>() != null)
            .Where(m => args.Length == 0 || $"{m.DeclaringType!.Name}.{m.Name}".Contains(args[0], StringComparison.OrdinalIgnoreCase)).ToList();
        var failed = 0;
        foreach (var test in tests)
        {
            var name = $"{test.DeclaringType!.Name}.{test.Name}";
            try
            {
                if (test.Invoke(null, null) is Task task) await task.WaitAsync(TimeSpan.FromMinutes(2));
                Console.WriteLine("ok    " + name);
            }
            catch (Exception error)
            {
                failed++;
                Console.WriteLine($"FAIL  {name}: {(error is TargetInvocationException { InnerException: { } inner } ? inner : error)}");
            }
        }
        Console.WriteLine($"{tests.Count - failed} passed, {failed} failed");
        return failed == 0 && tests.Count > 0 ? 0 : 1;
    }
}
