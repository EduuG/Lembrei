using Microsoft.EntityFrameworkCore;
using Reminder.Api.Contracts;
using Reminder.Api.Data;
using Reminder.Api.Models;
using System.Data;
using Microsoft.Data.Sqlite;

var builder = WebApplication.CreateBuilder(args);

const int DeletedRetentionDays = 90;

builder.Services.AddEndpointsApiExplorer();
builder.Services.AddSwaggerGen();
builder.Services.AddDbContext<AppDbContext>(options =>
    options.UseSqlite(BuildSqliteConnectionString(builder.Configuration)));

var app = builder.Build();

app.Use(async (context, next) =>
{
    await next();
    if (context.Response.StatusCode == 400)
    {
    }
});

app.UseExceptionHandler(errorApp =>
{
    errorApp.Run(async context =>
    {
        context.Response.StatusCode = 500;
        context.Response.ContentType = "application/json";
        await context.Response.WriteAsJsonAsync(new { error = "Internal server error" });
    });
});

if (app.Environment.IsDevelopment())
{
    app.UseSwagger();
    app.UseSwaggerUI();
}

using (var scope = app.Services.CreateScope())
{
    var db = scope.ServiceProvider.GetRequiredService<AppDbContext>();
    db.Database.EnsureCreated();
    EnsureSchemaCompatibility(db);
    PurgeOldDeletedTasks(db, DeletedRetentionDays);
}

app.MapGet("/tasks", async (AppDbContext db) =>
{
    PurgeOldDeletedTasks(db, DeletedRetentionDays);

    var tasks = await db.Tasks
        .AsNoTracking()
        .OrderBy(t => t.DueDate)
        .ToListAsync();

    return Results.Ok(tasks.Select(ToDto));
});

app.MapPost("/tasks", async (TaskDto incoming, AppDbContext db) =>
{
    var taskId = incoming.Id == Guid.Empty ? Guid.NewGuid() : incoming.Id;
    var existing = await db.Tasks.FindAsync(taskId);
    var incomingDueDateUtc = ResolveIncomingDateUtc(incoming.DueDate, incoming.DueDateEpochMillis);
    var incomingUpdatedAtUtc = ResolveIncomingDateUtc(incoming.UpdatedAt, incoming.UpdatedAtEpochMillis);

    if (existing is null)
    {
        var created = new TaskItem
        {
            Id = taskId,
            Title = incoming.Title,
            DueDate = incomingDueDateUtc,
            Deleted = incoming.Deleted,
            ReminderType = incoming.ReminderType,
            WeekdaysCsv = incoming.WeekdaysCsv,
            TimeHour = incoming.TimeHour,
            TimeMinute = incoming.TimeMinute,
            Completed = incoming.Completed,
            CompletedForEpochDay = incoming.CompletedForEpochDay,
            UpdatedAt = incomingUpdatedAtUtc,
            AlarmMode = incoming.AlarmMode
        };

        db.Tasks.Add(created);
        await db.SaveChangesAsync();
        return Results.Ok(ToDto(created));
    }

    if (incomingUpdatedAtUtc > NormalizeUtc(existing.UpdatedAt))
    {
        existing.Title = incoming.Title;
        existing.DueDate = incomingDueDateUtc;
        existing.Deleted = incoming.Deleted;
        existing.ReminderType = incoming.ReminderType;
        existing.WeekdaysCsv = incoming.WeekdaysCsv;
        existing.TimeHour = incoming.TimeHour;
        existing.TimeMinute = incoming.TimeMinute;
        existing.Completed = incoming.Completed;
        existing.CompletedForEpochDay = incoming.CompletedForEpochDay;
        existing.UpdatedAt = incomingUpdatedAtUtc;
        existing.AlarmMode = incoming.AlarmMode;

        try
        {
            await db.SaveChangesAsync();
        }
        catch (DbUpdateConcurrencyException)
        {
            await db.Entry(existing).ReloadAsync();
        }
    }

    return Results.Ok(ToDto(existing));
});

app.MapPost("/sync", async (SyncRequest request, AppDbContext db) =>
{
    foreach (var incoming in request.Tasks)
    {
        var taskId = incoming.Id == Guid.Empty ? Guid.NewGuid() : incoming.Id;
        var existing = await db.Tasks.FindAsync(taskId);
        var incomingDueDateUtc = ResolveIncomingDateUtc(incoming.DueDate, incoming.DueDateEpochMillis);
        var incomingUpdatedAtUtc = ResolveIncomingDateUtc(incoming.UpdatedAt, incoming.UpdatedAtEpochMillis);

        if (existing is null)
        {
            db.Tasks.Add(new TaskItem
            {
                Id = taskId,
                Title = incoming.Title,
                DueDate = incomingDueDateUtc,
                Deleted = incoming.Deleted,
                ReminderType = incoming.ReminderType,
                WeekdaysCsv = incoming.WeekdaysCsv,
                TimeHour = incoming.TimeHour,
                TimeMinute = incoming.TimeMinute,
                Completed = incoming.Completed,
                CompletedForEpochDay = incoming.CompletedForEpochDay,
                UpdatedAt = incomingUpdatedAtUtc,
                AlarmMode = incoming.AlarmMode
            });
            await db.SaveChangesAsync();
            continue;
        }

        if (incomingUpdatedAtUtc > NormalizeUtc(existing.UpdatedAt))
        {
            existing.Title = incoming.Title;
            existing.DueDate = incomingDueDateUtc;
            existing.Deleted = incoming.Deleted;
            existing.ReminderType = incoming.ReminderType;
            existing.WeekdaysCsv = incoming.WeekdaysCsv;
            existing.TimeHour = incoming.TimeHour;
            existing.TimeMinute = incoming.TimeMinute;
            existing.Completed = incoming.Completed;
            existing.CompletedForEpochDay = incoming.CompletedForEpochDay;
            existing.UpdatedAt = incomingUpdatedAtUtc;
            existing.AlarmMode = incoming.AlarmMode;

            try
            {
                await db.SaveChangesAsync();
            }
            catch (DbUpdateConcurrencyException)
            {
                await db.Entry(existing).ReloadAsync();
            }
        }
    }

    PurgeOldDeletedTasks(db, DeletedRetentionDays);

    var merged = await db.Tasks
        .AsNoTracking()
        .OrderBy(t => t.DueDate)
        .ToListAsync();

    return Results.Ok(merged.Select(ToDto));
});

app.MapPost("/maintenance/purge-deleted", (AppDbContext db, int? days) =>
{
    var retentionDays = days.GetValueOrDefault(DeletedRetentionDays);
    if (retentionDays < 1)
    {
        return Results.BadRequest(new { error = "days precisa ser >= 1" });
    }

    var purged = PurgeOldDeletedTasks(db, retentionDays);
    return Results.Ok(new { purged, retentionDays });
});

app.Run();

static TaskDto ToDto(TaskItem task) =>
    new(
        task.Id,
        task.Title,
        NormalizeUtc(task.DueDate),
        NormalizeUtc(task.UpdatedAt),
        task.Deleted,
        task.ReminderType,
        task.WeekdaysCsv,
        task.TimeHour,
        task.TimeMinute,
        task.Completed,
        task.CompletedForEpochDay,
        ToEpochMillis(task.DueDate),
        ToEpochMillis(task.UpdatedAt),
        task.AlarmMode
    );

static DateTime ResolveIncomingDateUtc(DateTime raw, long? epochMillis)
{
    if (epochMillis.HasValue)
    {
        return DateTimeOffset.FromUnixTimeMilliseconds(epochMillis.Value).UtcDateTime;
    }

    return NormalizeUtc(raw);
}

static DateTime NormalizeUtc(DateTime value)
{
    return value.Kind switch
    {
        DateTimeKind.Utc => value,
        DateTimeKind.Local => value.ToUniversalTime(),
        _ => DateTime.SpecifyKind(value, DateTimeKind.Utc)
    };
}

static long ToEpochMillis(DateTime value)
{
    return new DateTimeOffset(NormalizeUtc(value)).ToUnixTimeMilliseconds();
}

static string BuildSqliteConnectionString(ConfigurationManager configuration)
{
    var configuredPath = Environment.GetEnvironmentVariable("LEMBREI_API_DB_PATH");
    if (string.IsNullOrWhiteSpace(configuredPath))
    {
        var configuredConnection = configuration.GetConnectionString("Default");
        if (!string.IsNullOrWhiteSpace(configuredConnection))
        {
            var configuredBuilder = new SqliteConnectionStringBuilder(configuredConnection);
            configuredPath = configuredBuilder.DataSource;
        }
    }

    if (string.IsNullOrWhiteSpace(configuredPath))
    {
        configuredPath = "reminder.db";
    }

    string resolvedPath;
    if (Path.IsPathRooted(configuredPath))
    {
        resolvedPath = configuredPath;
    }
    else
    {
        var dataRoot = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
        if (string.IsNullOrWhiteSpace(dataRoot))
        {
            dataRoot = AppContext.BaseDirectory;
        }

        var appDataDirectory = Path.Combine(dataRoot, "Lembrei", "Api");
        Directory.CreateDirectory(appDataDirectory);
        resolvedPath = Path.Combine(appDataDirectory, configuredPath);
    }

    var builder = new SqliteConnectionStringBuilder
    {
        DataSource = resolvedPath
    };

    return builder.ToString();
}

static void EnsureSchemaCompatibility(AppDbContext db)
{
    var existingColumns = new HashSet<string>(StringComparer.OrdinalIgnoreCase);

    using (var connection = db.Database.GetDbConnection())
    {
        if (connection.State != ConnectionState.Open)
        {
            connection.Open();
        }

        using var command = connection.CreateCommand();
        command.CommandText = "PRAGMA table_info('Tasks')";

        using var reader = command.ExecuteReader();
        while (reader.Read())
        {
            existingColumns.Add(reader.GetString(1));
        }
    }

    AddColumnIfMissing(db, existingColumns, "ReminderType", "ALTER TABLE Tasks ADD COLUMN ReminderType TEXT NOT NULL DEFAULT 'TEMPORARY'");
    AddColumnIfMissing(db, existingColumns, "WeekdaysCsv", "ALTER TABLE Tasks ADD COLUMN WeekdaysCsv TEXT NULL");
    AddColumnIfMissing(db, existingColumns, "TimeHour", "ALTER TABLE Tasks ADD COLUMN TimeHour INTEGER NULL");
    AddColumnIfMissing(db, existingColumns, "TimeMinute", "ALTER TABLE Tasks ADD COLUMN TimeMinute INTEGER NULL");
    AddColumnIfMissing(db, existingColumns, "Completed", "ALTER TABLE Tasks ADD COLUMN Completed INTEGER NOT NULL DEFAULT 0");
    AddColumnIfMissing(db, existingColumns, "CompletedForEpochDay", "ALTER TABLE Tasks ADD COLUMN CompletedForEpochDay INTEGER NULL");
    AddColumnIfMissing(db, existingColumns, "AlarmMode", "ALTER TABLE Tasks ADD COLUMN AlarmMode INTEGER NOT NULL DEFAULT 0");
    db.Database.ExecuteSqlRaw("CREATE INDEX IF NOT EXISTS IX_Tasks_Deleted_UpdatedAt ON Tasks (Deleted, UpdatedAt)");
}

static void AddColumnIfMissing(AppDbContext db, HashSet<string> existingColumns, string columnName, string sql)
{
    if (existingColumns.Contains(columnName))
    {
        return;
    }

    db.Database.ExecuteSqlRaw(sql);
    existingColumns.Add(columnName);
}

static int PurgeOldDeletedTasks(AppDbContext db, int retentionDays)
{
    var cutoff = DateTime.UtcNow.AddDays(-retentionDays);
    var purged = db.Tasks
        .Where(t => t.Deleted && t.UpdatedAt < cutoff)
        .ExecuteDelete();

    return purged;
}
