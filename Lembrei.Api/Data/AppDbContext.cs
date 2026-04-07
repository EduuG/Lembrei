using Microsoft.EntityFrameworkCore;
using Reminder.Api.Models;

namespace Reminder.Api.Data;

public sealed class AppDbContext(DbContextOptions<AppDbContext> options) : DbContext(options)
{
    public DbSet<TaskItem> Tasks => Set<TaskItem>();

    protected override void OnModelCreating(ModelBuilder modelBuilder)
    {
        modelBuilder.Entity<TaskItem>(entity =>
        {
            entity.HasKey(t => t.Id);
            entity.Property(t => t.Title).HasMaxLength(200).IsRequired();
            entity.Property(t => t.ReminderType).HasMaxLength(24).IsRequired();
            entity.Property(t => t.WeekdaysCsv).HasMaxLength(32);
            entity.HasIndex(t => t.UpdatedAt);
            entity.HasIndex(t => t.Completed);
            entity.HasIndex(t => new { t.Deleted, t.UpdatedAt });
        });
    }
}
