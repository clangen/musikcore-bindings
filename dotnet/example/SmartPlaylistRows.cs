using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Musikcore;
using static Musikcube.WinUI.SmartRule;

namespace Musikcube.WinUI;

public sealed partial class SmartPlaylistEditor
{
    private const int RowHeight = 32;
    private const int Indent = 14;
    private readonly Dictionary<SmartRule, Grid> rowControls = [];
    private readonly Brush marker = new SolidColorBrush(Microsoft.UI.ColorHelper.FromArgb(255, 250, 189, 47));
    private Grid? highlighted;

    private static string OrderLabel(TrackSort sort) => sort switch
    {
        TrackSort.DateAddedAscending => "First added",
        TrackSort.DateAddedDescending => "Recently added",
        TrackSort.DateUpdatedAscending => "First updated",
        TrackSort.DateUpdatedDescending => "Recently updated",
        TrackSort.LastPlayedAscending => "Least recently played",
        TrackSort.LastPlayedDescending => "Recently played",
        TrackSort.RatingAscending => "Lowest rated",
        TrackSort.RatingDescending => "Highest rated",
        TrackSort.PlayCountAscending => "Least played",
        TrackSort.PlayCountDescending => "Most played",
        _ => sort.ToString()
    };

    private static string ComparisonLabel(PredicateComparison comparison) => comparison switch
    {
        PredicateComparison.Equal => "is",
        PredicateComparison.Contains => "contains",
        PredicateComparison.StartsWith => "starts with",
        PredicateComparison.Missing => "is missing",
        PredicateComparison.Less => "is less than",
        PredicateComparison.AtMost => "is at most",
        PredicateComparison.Greater => "is greater than",
        PredicateComparison.AtLeast => "is at least",
        PredicateComparison.Before => "is before",
        PredicateComparison.OnOrAfter => "is on or after",
        PredicateComparison.InLastDays => "is in the last",
        PredicateComparison.OlderThanDays => "is older than",
        _ => comparison.ToString()
    };

    private static string FieldLabel(string key) => key.StartsWith("tag:", StringComparison.Ordinal)
        ? key : char.ToUpperInvariant(key[0]) + key[1..].Replace('_', ' ');

    private static TextBlock Label(string text) => new()
    {
        Text = text,
        VerticalAlignment = VerticalAlignment.Center
    };

    private static void Add(Grid grid, FrameworkElement element, GridLength? width = null)
    {
        Grid.SetColumn(element, grid.ColumnDefinitions.Count);
        grid.ColumnDefinitions.Add(new ColumnDefinition { Width = width ?? GridLength.Auto });
        grid.Children.Add(element);
    }

    private static readonly GridLength Fill = new(1, GridUnitType.Star);

    private static Button ActionButton(string text, Action action)
    {
        var button = new Button { Content = text, Height = RowHeight, Padding = new Thickness(10, 3, 10, 4) };
        button.Click += (_, _) => action();
        return button;
    }

    private ComboBox Picker(string name, string[] labels, int selected, Action<int> changed)
    {
        var picker = new ComboBox
        {
            Style = (Style)Resources["Picker"],
            ItemsSource = labels,
            SelectedIndex = selected,
            PlaceholderText = name
        };
        AutomationProperties.SetName(picker, name);
        picker.SelectionChanged += (_, _) =>
        {
            if (ready && picker.SelectedIndex >= 0 && selected != picker.SelectedIndex)
            {
                selected = picker.SelectedIndex;
                changed(selected);
            }
        };
        return picker;
    }

    private void Highlight(SmartRule? invalid)
    {
        if (highlighted is not null)
        {
            highlighted.BorderBrush = null;
        }
        highlighted = invalid is null ? null : rowControls.GetValueOrDefault(invalid);
        if (highlighted is not null)
        {
            highlighted.BorderBrush = marker;
        }
    }

    // Use a flat set of rows with visual indentation. A large nested query
    // still has a single scroll area and the root actions stay in view.
    private void RenderRules(SmartRule? added = null)
    {
        rowControls.Clear();
        Rows.Children.Clear();
        RuleHeader.Children.Clear();
        RuleHeader.ColumnDefinitions.Clear();
        RuleHeader.ColumnSpacing = 8;
        AddGroupControls(RuleHeader, root);
        if (root.Children.Count == 0)
        {
            Rows.Children.Add(Label("No rules. Includes every track in the selected source."));
        }
        RenderChildren(root, 0);
        if (added is not null)
        {
            var row = rowControls[added];
            row.Loaded += (_, _) => row.StartBringIntoView();
        }
    }

    private void RenderChildren(Group parent, int depth)
    {
        foreach (var child in parent.Children)
        {
            var row = new Grid
            {
                ColumnSpacing = 6,
                Margin = new Thickness(Math.Min(depth, 6) * Indent, 0, 0, 0),
                Padding = new Thickness(5, 0, 0, 0),
                BorderThickness = new Thickness(2, 0, 0, 0)
            };
            rowControls[child] = row;
            Rows.Children.Add(row);
            if (child is Group group)
            {
                AddGroupControls(row, group);
            }
            else
            {
                Add(row, Exclusion(child));
                if (child is Condition condition)
                {
                    Add(row, ConditionControls(condition), Fill);
                }
                else
                {
                    Add(row, Label("Every track"), Fill);
                }
            }

            var remove = ActionButton("×", () =>
            {
                parent.Children.Remove(child);
                if (root.Children.Count == 0)
                {
                    root.Exclude = false;
                }
                RenderRules();
                ValidateDraft();
            });
            remove.Width = RowHeight;
            remove.FontSize = 18;
            remove.Padding = new Thickness(0);
            var label = child is Group ? "Remove group" : "Remove rule";
            ToolTipService.SetToolTip(remove, label);
            AutomationProperties.SetName(remove, label);
            Add(row, remove);

            if (child is Group nested)
            {
                RenderChildren(nested, depth + 1);
            }
        }
    }

    private CheckBox Exclusion(SmartRule rule)
    {
        var exclude = new CheckBox { Content = "Not", MinWidth = 0, IsChecked = rule.Exclude };
        exclude.Click += (_, _) =>
        {
            rule.Exclude = exclude.IsChecked == true;
            ValidateDraft();
        };
        return exclude;
    }

    private void AddGroupControls(Grid row, Group group)
    {
        void Append(bool nested)
        {
            var rule = Condition.Blank(schema);
            group.Children.Add(nested ? new Group { Children = { rule } } : rule);
            RenderRules(rule);
            ValidateDraft();
        }

        var negate = Exclusion(group);
        var match = Picker("Match rules", ["Match all", "Match any"], group.Any ? 1 : 0, index =>
        {
            group.Any = index == 1;
            ValidateDraft();
        });
        negate.IsEnabled = match.IsEnabled = group != root || group.Children.Count > 0;
        Add(row, negate);
        Add(row, match, new GridLength(126));
        Add(row, new Grid(), Fill);
        Add(row, ActionButton("+ Rule", () => Append(false)));
        Add(row, ActionButton("+ Group", () => Append(true)));
    }

    private Grid ConditionControls(Condition rule)
    {
        var grid = new Grid { ColumnSpacing = 6 };
        var keys = schema.Fields.Select(field => field.Key).ToList();
        // A previously indexed tag can disappear from discovery when its
        // last track disappears or the source changes. Keep its exact key.
        if (!keys.Contains(rule.Field))
        {
            keys.Add(rule.Field);
        }
        var comparison = new ContentControl { HorizontalContentAlignment = HorizontalAlignment.Stretch };
        var value = new ContentControl { HorizontalContentAlignment = HorizontalAlignment.Stretch };

        void BindTests()
        {
            var tests = schema.TestsFor(rule.Field).ToList();
            comparison.Content = Picker("Comparison", tests.Select(test => ComparisonLabel(test.Comparison)).ToArray(),
                tests.FindIndex(test => test.Comparison == rule.Comparison), index =>
                {
                    rule.Change(schema, rule.Field, tests[index]);
                    value.Content = OperandControl(rule);
                    ValidateDraft();
                });
            value.Content = OperandControl(rule);
        }

        var fields = Picker("Field", keys.Select(FieldLabel).ToArray(), keys.IndexOf(rule.Field), index =>
        {
            var key = keys[index];
            var tests = schema.TestsFor(key);
            rule.Change(schema, key, tests.FirstOrDefault(test => test.Comparison == rule.Comparison) ?? tests.First());
            BindTests();
            ValidateDraft();
        });
        Add(grid, fields, Fill);
        Add(grid, comparison, new GridLength(155));
        Add(grid, value, new GridLength(1.3, GridUnitType.Star));
        BindTests();
        return grid;
    }

    private FrameworkElement? OperandControl(Condition rule)
    {
        var test = rule.Test(schema);
        if (test is null || test.Operand == PredicateOperand.None)
        {
            return null;
        }
        if (test.Operand == PredicateOperand.Rating)
        {
            var ratings = Enumerable.Range((int)test.Minimum, (int)(test.Maximum - test.Minimum + 1)).ToArray();
            return Picker("Rating", ratings.Select(n => n switch
            {
                0 => "Unrated",
                1 => "1 star",
                _ => $"{n} stars"
            }).ToArray(), Array.FindIndex(ratings, n => n.ToString() == rule.Input), index =>
            {
                rule.Input = ratings[index].ToString();
                ValidateDraft();
            });
        }

        var input = new TextBox
        {
            MinWidth = 0,
            FontSize = 13,
            Text = rule.Input,
            PlaceholderText = test.Operand switch
            {
                PredicateOperand.UtcSeconds => "YYYY-MM-DD HH:MM:SS",
                PredicateOperand.Text => "Value",
                _ => "Number"
            }
        };
        AutomationProperties.SetName(input, "Rule value");
        input.TextChanged += (_, _) =>
        {
            if (rule.Input != input.Text)
            {
                rule.Input = input.Text;
                ValidateDraft();
            }
        };
        if (test.Operand is not (PredicateOperand.Seconds or PredicateOperand.Days))
        {
            return input;
        }

        var grid = new Grid { ColumnSpacing = 6 };
        Add(grid, input, Fill);
        Add(grid, Label(test.Operand == PredicateOperand.Days ? "days" : "seconds"));
        return grid;
    }
}
