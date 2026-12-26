using System.Globalization;
using Musikcore;
using P = Musikcore.TrackPredicate;

namespace Musikcube.WinUI;

// A draft can contain incomplete values or empty groups. Only a validated
// tree crosses into musikcore, for both the live count and the final save.
internal abstract class SmartRule
{
    private int negations;

    internal bool Exclude
    {
        get => negations % 2 != 0;
        set => negations = value ? 1 : 0;
    }

    internal sealed record Problem(SmartRule Rule, string Message);

    internal static Group Load(P predicate, TrackPredicateQuerySchema schema)
    {
        if (predicate is P.MatchAll)
        {
            return new Group();
        }
        var rule = Read(predicate, schema);
        return rule as Group ?? new Group { SingleRoot = true, Children = { rule } };
    }

    private static SmartRule Read(P predicate, TrackPredicateQuerySchema schema)
    {
        // Other clients may have written multiple NOTs, or a single bare
        // condition. Keep the saved shape until the user changes it.
        int count = 0;
        while (predicate is P.Not inverted)
        {
            predicate = inverted.Child;
            count++;
        }

        SmartRule rule = predicate switch
        {
            P.All all => ReadGroup(all.Children, false),
            P.Any any => ReadGroup(any.Children, true),
            P.MatchAll => new Everything(),
            P.Text text => new Condition(text.Field, text.Comparison, text.Value),
            P.Missing missing => new Condition(missing.Field, PredicateComparison.Missing, ""),
            P.Number number => Condition.FromNumber(number, schema),
            _ => throw new InvalidDataException("Unknown playlist rule.")
        };
        rule.negations = count;
        return rule;

        Group ReadGroup(IReadOnlyList<P> children, bool any)
        {
            var group = new Group { Any = any };
            group.Children.AddRange(children.Select(child => Read(child, schema)));
            return group;
        }
    }

    internal P? Build(TrackPredicateQuerySchema schema, out Problem? problem)
    {
        problem = null;
        P? result;
        if (this is Group group)
        {
            if (group.Children.Count == 0)
            {
                problem = new(this, "Add a rule to the empty group or remove it.");
                return null;
            }

            var children = new List<P>();
            foreach (var child in group.Children)
            {
                var predicate = child.Build(schema, out problem);
                if (predicate is null)
                {
                    return null;
                }
                children.Add(predicate);
            }
            result = group.SingleRoot && children.Count == 1 && !group.Any ? children[0]
                : group.Any ? new P.Any(children.ToArray()) : new P.All(children.ToArray());
        }
        else if (this is Condition condition)
        {
            result = condition.Compare(schema, out problem);
            if (result is null)
            {
                return null;
            }
        }
        else
        {
            result = new P.MatchAll();
        }

        for (int i = 0; i < negations; ++i)
        {
            result = new P.Not(result);
        }
        return result;
    }

    internal sealed class Everything : SmartRule;

    internal sealed class Group : SmartRule
    {
        internal bool SingleRoot { get; init; }
        internal bool Any { get; set; }
        internal List<SmartRule> Children { get; } = [];

        // The empty editor means no filter. Never silently treat an empty
        // subgroup as a wildcard inside a larger expression.
        internal P? BuildRoot(TrackPredicateQuerySchema schema, out Problem? problem)
        {
            problem = null;
            return Children.Count == 0 ? new P.MatchAll() : Build(schema, out problem);
        }
    }

    internal sealed class Condition(string field, PredicateComparison comparison, string input) : SmartRule
    {
        private const string Timestamp = "yyyy-MM-dd HH:mm:ss";
        private long? originalTime;
        internal string Field { get; private set; } = field;
        internal PredicateComparison Comparison { get; private set; } = comparison;
        internal string Input { get; set; } = input;

        internal static Condition Blank(TrackPredicateQuerySchema schema)
        {
            var field = schema.Fields.First().Key;
            return new(field, DefaultTest(schema, field).Comparison, "");
        }

        private static PredicateTest DefaultTest(TrackPredicateQuerySchema schema, string key)
        {
            var tests = schema.TestsFor(key);
            return tests.FirstOrDefault(test => test.Comparison == PredicateComparison.Contains) ?? tests.First();
        }

        internal void ChangeField(TrackPredicateQuerySchema schema, string key)
        {
            var previous = Test(schema);
            var compatible = schema.TestsFor(key).FirstOrDefault(test => test.Comparison == Comparison &&
                (test.Type != PredicateFieldType.Text || previous?.Type == PredicateFieldType.Text));
            Change(schema, key, compatible ?? DefaultTest(schema, key));
        }

        internal static Condition FromNumber(P.Number number, TrackPredicateQuerySchema schema)
        {
            var rule = new Condition(number.Field, number.Comparison, number.Value.ToString(CultureInfo.InvariantCulture));
            if (rule.Test(schema)?.Operand == PredicateOperand.UtcSeconds)
            {
                rule.originalTime = number.Value;
                rule.Input = DisplayTime(number.Value);
            }
            return rule;
        }

        internal PredicateTest? Test(TrackPredicateQuerySchema schema) =>
            schema.TestsFor(Field).FirstOrDefault(test => test.Comparison == Comparison);

        internal void Change(TrackPredicateQuerySchema schema, string key, PredicateTest test)
        {
            if (Test(schema)?.Operand != test.Operand)
            {
                Input = "";
                originalTime = null;
            }
            Field = key;
            Comparison = test.Comparison;
        }

        private static string DisplayTime(long seconds) =>
            DateTimeOffset.FromUnixTimeSeconds(seconds).LocalDateTime.ToString(Timestamp, CultureInfo.InvariantCulture);

        private bool ReadTime(out long seconds)
        {
            // During a fall-back hour the same local clock value can identify
            // two instants. Preserve the saved instant for unedited dates.
            if (originalTime is long saved && Input == DisplayTime(saved))
            {
                seconds = saved;
                return true;
            }

            seconds = 0;
            if (!DateTime.TryParseExact(Input.Trim(), [Timestamp, "yyyy-MM-dd HH:mm", "yyyy-MM-dd"],
                CultureInfo.InvariantCulture, DateTimeStyles.None, out var date) ||
                TimeZoneInfo.Local.IsInvalidTime(date) || TimeZoneInfo.Local.IsAmbiguousTime(date))
            {
                return false;
            }
            seconds = new DateTimeOffset(date).ToUnixTimeSeconds();
            return true;
        }

        internal P? Compare(TrackPredicateQuerySchema schema, out Problem? problem)
        {
            problem = null;
            var test = Test(schema);
            if (test is null)
            {
                problem = new(this, "Choose an available field and comparison.");
                return null;
            }
            if (test.Operand == PredicateOperand.None)
            {
                return new P.Missing(Field);
            }
            if (test.Operand == PredicateOperand.Text)
            {
                if (Input.Length == 0)
                {
                    problem = new(this, "Enter a value for the highlighted rule.");
                    return null;
                }
                return new P.Text(Field, Comparison, Input);
            }

            long value;
            if (test.Operand == PredicateOperand.UtcSeconds)
            {
                if (!ReadTime(out value))
                {
                    problem = new(this, "Enter an unambiguous local date (YYYY-MM-DD) with an optional time (HH:MM:SS).");
                    return null;
                }
            }
            else if (!long.TryParse(Input, NumberStyles.Integer, CultureInfo.InvariantCulture, out value))
            {
                problem = new(this, "Enter a whole number for the highlighted rule.");
                return null;
            }

            if (value < test.Minimum || value > test.Maximum)
            {
                problem = new(this, $"Enter a value between {test.Minimum} and {test.Maximum}.");
                return null;
            }
            return new P.Number(Field, Comparison, value);
        }
    }
}
