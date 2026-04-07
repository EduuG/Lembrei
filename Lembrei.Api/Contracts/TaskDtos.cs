using System.ComponentModel.DataAnnotations;

namespace Reminder.Api.Contracts;

public sealed record TaskDto(
    Guid Id,
    [Required(ErrorMessage = "Title é obrigatório")]
    [StringLength(200, MinimumLength = 1, ErrorMessage = "Title deve ter entre 1 e 200 caracteres")]
    string Title,
    DateTime DueDate,
    DateTime UpdatedAt,
    bool Deleted,
    string ReminderType,
    string? WeekdaysCsv,
    [Range(0, 23, ErrorMessage = "TimeHour deve estar entre 0 e 23")]
    int? TimeHour,
    [Range(0, 59, ErrorMessage = "TimeMinute deve estar entre 0 e 59")]
    int? TimeMinute,
    bool Completed,
    long? CompletedForEpochDay,
    long? DueDateEpochMillis = null,
    long? UpdatedAtEpochMillis = null,
    bool AlarmMode = false
);

public sealed record SyncRequest(
    [Required(ErrorMessage = "Tasks é obrigatório")]
    List<TaskDto> Tasks);
