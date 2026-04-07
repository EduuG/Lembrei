namespace Reminder.Api.Models;

public sealed class TaskItem
{
    public Guid Id { get; set; }
    public string Title { get; set; } = string.Empty;
    public DateTime DueDate { get; set; }
    public DateTime UpdatedAt { get; set; }
    public bool Deleted { get; set; }
    public string ReminderType { get; set; } = "TEMPORARY";
    public string? WeekdaysCsv { get; set; }
    public int? TimeHour { get; set; }
    public int? TimeMinute { get; set; }
    public bool Completed { get; set; }
    public long? CompletedForEpochDay { get; set; }
    public bool AlarmMode { get; set; }
}
