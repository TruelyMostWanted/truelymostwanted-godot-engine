using System;
using System.Diagnostics;
using System.Diagnostics.CodeAnalysis;
using System.Runtime.InteropServices;

#nullable enable

namespace Godot
{
    /// <summary>
    /// One duration, such as 4 hours or 2.4 ms, positive or negative and exact to one microsecond.
    /// A result out of range stays at the largest or smallest value, about 292,000 years,
    /// and prints an error.
    /// </summary>
    [Serializable]
    [StackTraceHidden] // Errors name the line of the caller.
    [StructLayout(LayoutKind.Sequential)]
    public struct TimeSpan : IEquatable<TimeSpan>, IComparable<TimeSpan>
    {
        private const long Millisecond = 1000;
        private const long Second = 1000 * Millisecond;
        private const long Minute = 60 * Second;
        private const long Hour = 60 * Minute;
        private const long Day = 24 * Hour;

        // .NET counts in ticks of 100 ns.
        private const long MaxNetMicroseconds = long.MaxValue / System.TimeSpan.TicksPerMicrosecond;

        // The only field: C++ reads these 8 bytes as an `int64_t`.
        private long _totalMicroseconds;

        /// <summary>
        /// The days part of the duration, negative for a negative duration.
        /// Setting it replaces only this part.
        /// </summary>
        /// <value>2 days, 3 hours and 30 minutes give <c>2</c>.</value>
        public long Days
        {
            readonly get => _totalMicroseconds / Day;
            set => SetPart(Days, value, Day);
        }

        /// <summary>
        /// The hours part of the duration, from -23 to 23, negative for a negative duration.
        /// Setting it replaces only this part, and too large a number carries over.
        /// </summary>
        /// <value>2 days, 3 hours and 30 minutes give <c>3</c>.</value>
        public long Hours
        {
            readonly get => _totalMicroseconds / Hour % 24;
            set => SetPart(Hours, value, Hour);
        }

        /// <summary>
        /// The minutes part of the duration, from -59 to 59, negative for a negative duration.
        /// Setting it replaces only this part, and too large a number carries over.
        /// </summary>
        /// <value>90 minutes give <c>30</c>.</value>
        public long Minutes
        {
            readonly get => _totalMicroseconds / Minute % 60;
            set => SetPart(Minutes, value, Minute);
        }

        /// <summary>
        /// The seconds part of the duration, from -59 to 59, negative for a negative duration.
        /// Setting it replaces only this part, and too large a number carries over.
        /// </summary>
        /// <value>90 seconds give <c>30</c>.</value>
        public long Seconds
        {
            readonly get => _totalMicroseconds / Second % 60;
            set => SetPart(Seconds, value, Second);
        }

        /// <summary>
        /// The milliseconds part of the duration, from -999 to 999, negative for a negative duration.
        /// Setting it replaces only this part, and too large a number carries over.
        /// </summary>
        /// <value>2.4 ms give <c>2</c>.</value>
        public long Milliseconds
        {
            readonly get => _totalMicroseconds / Millisecond % 1000;
            set => SetPart(Milliseconds, value, Millisecond);
        }

        /// <summary>
        /// The microseconds part of the duration, from -999 to 999, negative for a negative duration.
        /// Setting it replaces only this part, and too large a number carries over.
        /// </summary>
        /// <value>2.4 ms give <c>400</c>.</value>
        public long Microseconds
        {
            readonly get => _totalMicroseconds % 1000;
            set => SetPart(Microseconds, value, 1);
        }

        /// <summary>
        /// The whole duration in days, with fractions.
        /// </summary>
        /// <value>36 hours give <c>1.5</c>.</value>
        public readonly double TotalDays => (double)_totalMicroseconds / Day;

        /// <summary>
        /// The whole duration in hours, with fractions.
        /// </summary>
        /// <value>90 minutes give <c>1.5</c>.</value>
        public readonly double TotalHours => (double)_totalMicroseconds / Hour;

        /// <summary>
        /// The whole duration in minutes, with fractions.
        /// </summary>
        /// <value>90 minutes give <c>90.0</c>.</value>
        public readonly double TotalMinutes => (double)_totalMicroseconds / Minute;

        /// <summary>
        /// The whole duration in seconds, with fractions.
        /// </summary>
        /// <value>90 minutes give <c>5400.0</c>.</value>
        public readonly double TotalSeconds => (double)_totalMicroseconds / Second;

        /// <summary>
        /// The whole duration in milliseconds, with fractions.
        /// </summary>
        /// <value>2.4 ms give <c>2.4</c>.</value>
        public readonly double TotalMilliseconds => (double)_totalMicroseconds / Millisecond;

        /// <summary>
        /// The whole duration in microseconds. This is the stored value, so it is exact.
        /// </summary>
        /// <value>2.4 ms give <c>2400</c>.</value>
        public readonly long TotalMicroseconds => _totalMicroseconds;

        /// <summary>
        /// Constructs a copy of the given <see cref="TimeSpan"/>.
        /// </summary>
        /// <param name="from">The duration to copy.</param>
        public TimeSpan(TimeSpan from)
        {
            _totalMicroseconds = from._totalMicroseconds;
        }

        /// <summary>
        /// Constructs a <see cref="TimeSpan"/> from the sum of all units. Every number can be negative.
        /// A sum out of range stays at the largest or smallest value, <see cref="double.NaN"/> gives zero,
        /// both with an error.
        /// </summary>
        /// <param name="days">The number of days.</param>
        /// <param name="hours">The number of hours, also more than 23.</param>
        /// <param name="minutes">The number of minutes, also more than 59.</param>
        /// <param name="seconds">The number of seconds, also more than 59.</param>
        /// <param name="milliseconds">The number of milliseconds, rounded to the nearest microsecond.</param>
        public TimeSpan(long days, long hours, long minutes, long seconds, double milliseconds)
        {
            if (double.IsNaN(milliseconds))
            {
                GD.PushError("Cannot create a TimeSpan from NAN, it is zero.");
                return;
            }

            _totalMicroseconds = Limit(((Int128)days * Day) + ((Int128)hours * Hour) + ((Int128)minutes * Minute)
                + ((Int128)seconds * Second) + Round(milliseconds * Millisecond));
        }

        /// <summary>
        /// Creates a duration from days. A value out of range gives the largest or smallest value,
        /// <see cref="double.NaN"/> gives zero, both with an error.
        /// </summary>
        /// <param name="days">The number of days, 1.5 gives 36 hours.</param>
        /// <returns>The duration, rounded to the nearest microsecond.</returns>
        public static TimeSpan FromDays(double days) => FromUnit(days, Day);

        /// <summary>
        /// Creates a duration from hours. A value out of range gives the largest or smallest value,
        /// <see cref="double.NaN"/> gives zero, both with an error.
        /// </summary>
        /// <param name="hours">The number of hours.</param>
        /// <returns>The duration, rounded to the nearest microsecond.</returns>
        public static TimeSpan FromHours(double hours) => FromUnit(hours, Hour);

        /// <summary>
        /// Creates a duration from minutes. A value out of range gives the largest or smallest value,
        /// <see cref="double.NaN"/> gives zero, both with an error.
        /// </summary>
        /// <param name="minutes">The number of minutes, 90 gives 1 hour and 30 minutes.</param>
        /// <returns>The duration, rounded to the nearest microsecond.</returns>
        public static TimeSpan FromMinutes(double minutes) => FromUnit(minutes, Minute);

        /// <summary>
        /// Creates a duration from seconds. A value out of range gives the largest or smallest value,
        /// <see cref="double.NaN"/> gives zero, both with an error.
        /// </summary>
        /// <param name="seconds">The number of seconds, 0.5 gives 500 ms.</param>
        /// <returns>The duration, rounded to the nearest microsecond.</returns>
        public static TimeSpan FromSeconds(double seconds) => FromUnit(seconds, Second);

        /// <summary>
        /// Creates a duration from milliseconds. A value out of range gives the largest or smallest value,
        /// <see cref="double.NaN"/> gives zero, both with an error.
        /// </summary>
        /// <param name="milliseconds">The number of milliseconds, 2.4 gives 2400 microseconds.</param>
        /// <returns>The duration, rounded to the nearest microsecond.</returns>
        public static TimeSpan FromMilliseconds(double milliseconds) => FromUnit(milliseconds, Millisecond);

        /// <summary>
        /// Creates a duration from microseconds. Every number is in range.
        /// </summary>
        /// <param name="microseconds">The number of microseconds, 2400 gives 2.4 ms.</param>
        /// <returns>The duration.</returns>
        public static TimeSpan FromMicroseconds(long microseconds)
        {
            TimeSpan span = default;
            span._totalMicroseconds = microseconds;
            return span;
        }

        private static TimeSpan FromUnit(double value, long unit)
        {
            if (double.IsNaN(value))
            {
                GD.PushError("Cannot create a TimeSpan from NAN, it is zero.");
                return default;
            }

            return FromMicroseconds(Limit(Round(value * unit)));
        }

        private void SetPart(long oldPart, long newPart, long unit)
        {
            _totalMicroseconds = Limit(_totalMicroseconds - ((Int128)oldPart * unit) + ((Int128)newPart * unit));
        }

        // Half a microsecond is rounded away from zero, as in C++. 1e36 is out of range in every sum and fits into 128 bits.
        private static Int128 Round(double microseconds)
        {
            return (Int128)Math.Clamp(Math.Round(microseconds, MidpointRounding.AwayFromZero), -1e36, 1e36);
        }

        // Only an end result is limited, never a step on the way.
        private static long Limit(Int128 microseconds)
        {
            if (microseconds > long.MaxValue)
            {
                GD.PushError("The TimeSpan is too large, it stays at the largest value.");
                return long.MaxValue;
            }

            if (microseconds < long.MinValue)
            {
                GD.PushError("The TimeSpan is too small, it stays at the smallest value.");
                return long.MinValue;
            }

            return (long)microseconds;
        }

        /// <summary>
        /// Converts a <see cref="System.TimeSpan"/> of .NET to a <see cref="TimeSpan"/>.
        /// .NET counts in 100 ns, a rest below 1 microsecond is cut off.
        /// To calculate with or compare both types, convert one side first.
        /// </summary>
        /// <param name="value">The duration of .NET.</param>
        public static implicit operator TimeSpan(System.TimeSpan value)
        {
            return FromMicroseconds(value.Ticks / System.TimeSpan.TicksPerMicrosecond);
        }

        /// <summary>
        /// Converts a <see cref="TimeSpan"/> to a <see cref="System.TimeSpan"/> of .NET.
        /// A duration too long for .NET, about 29,000 years, stays at its largest or smallest value,
        /// with an error.
        /// To calculate with or compare both types, convert one side first.
        /// </summary>
        /// <param name="value">The duration to convert.</param>
        public static implicit operator System.TimeSpan(TimeSpan value)
        {
            if (value._totalMicroseconds > MaxNetMicroseconds)
            {
                GD.PushError("The TimeSpan is too large for .NET, it stays at the largest value.");
                return System.TimeSpan.MaxValue;
            }

            if (value._totalMicroseconds < -MaxNetMicroseconds)
            {
                GD.PushError("The TimeSpan is too small for .NET, it stays at the smallest value.");
                return System.TimeSpan.MinValue;
            }

            return new System.TimeSpan(value._totalMicroseconds * System.TimeSpan.TicksPerMicrosecond);
        }

        /// <summary>
        /// Adds two durations. 1 hour and 30 minutes give 90 minutes.
        /// A result out of range stays at the largest or smallest value, with an error.
        /// </summary>
        /// <param name="left">The left duration.</param>
        /// <param name="right">The right duration.</param>
        /// <returns>The sum of both durations.</returns>
        public static TimeSpan operator +(TimeSpan left, TimeSpan right)
        {
            return FromMicroseconds(Limit((Int128)left._totalMicroseconds + right._totalMicroseconds));
        }

        /// <summary>
        /// Subtracts one duration from another. 1 hour minus 3 hours gives -2 hours.
        /// A result out of range stays at the largest or smallest value, with an error.
        /// </summary>
        /// <param name="left">The left duration.</param>
        /// <param name="right">The right duration.</param>
        /// <returns>The left duration without the right one.</returns>
        public static TimeSpan operator -(TimeSpan left, TimeSpan right)
        {
            return FromMicroseconds(Limit((Int128)left._totalMicroseconds - right._totalMicroseconds));
        }

        /// <summary>
        /// Gives the same length with the other sign.
        /// The smallest value gives the largest one, with an error.
        /// </summary>
        /// <param name="span">The duration to negate.</param>
        /// <returns>The negated duration.</returns>
        public static TimeSpan operator -(TimeSpan span)
        {
            return FromMicroseconds(Limit(-(Int128)span._totalMicroseconds));
        }

        /// <summary>
        /// Returns <see langword="true"/> if both durations have the same length.
        /// </summary>
        /// <param name="left">The left duration.</param>
        /// <param name="right">The right duration.</param>
        /// <returns>Whether or not the durations are equal.</returns>
        public static bool operator ==(TimeSpan left, TimeSpan right)
        {
            return left._totalMicroseconds == right._totalMicroseconds;
        }

        /// <summary>
        /// Returns <see langword="true"/> if the lengths of the durations differ.
        /// </summary>
        /// <param name="left">The left duration.</param>
        /// <param name="right">The right duration.</param>
        /// <returns>Whether or not the durations are different.</returns>
        public static bool operator !=(TimeSpan left, TimeSpan right)
        {
            return left._totalMicroseconds != right._totalMicroseconds;
        }

        /// <summary>
        /// Returns <see langword="true"/> if the left duration is shorter. -2 hours are less than zero.
        /// </summary>
        /// <param name="left">The left duration.</param>
        /// <param name="right">The right duration.</param>
        /// <returns>Whether or not the left duration is shorter.</returns>
        public static bool operator <(TimeSpan left, TimeSpan right)
        {
            return left._totalMicroseconds < right._totalMicroseconds;
        }

        /// <summary>
        /// Returns <see langword="true"/> if the left duration is shorter or equal.
        /// </summary>
        /// <param name="left">The left duration.</param>
        /// <param name="right">The right duration.</param>
        /// <returns>Whether or not the left duration is shorter or equal.</returns>
        public static bool operator <=(TimeSpan left, TimeSpan right)
        {
            return left._totalMicroseconds <= right._totalMicroseconds;
        }

        /// <summary>
        /// Returns <see langword="true"/> if the left duration is longer.
        /// </summary>
        /// <param name="left">The left duration.</param>
        /// <param name="right">The right duration.</param>
        /// <returns>Whether or not the left duration is longer.</returns>
        public static bool operator >(TimeSpan left, TimeSpan right)
        {
            return left._totalMicroseconds > right._totalMicroseconds;
        }

        /// <summary>
        /// Returns <see langword="true"/> if the left duration is longer or equal.
        /// </summary>
        /// <param name="left">The left duration.</param>
        /// <param name="right">The right duration.</param>
        /// <returns>Whether or not the left duration is longer or equal.</returns>
        public static bool operator >=(TimeSpan left, TimeSpan right)
        {
            return left._totalMicroseconds >= right._totalMicroseconds;
        }

        /// <summary>
        /// Compares this duration with another one, for example to sort an array.
        /// </summary>
        /// <param name="other">The other duration.</param>
        /// <returns>A negative number if this duration is shorter, 0 if both are equal, else a positive number.</returns>
        public readonly int CompareTo(TimeSpan other)
        {
            return _totalMicroseconds.CompareTo(other._totalMicroseconds);
        }

        /// <summary>
        /// Returns <see langword="true"/> if <paramref name="obj"/> is a <see cref="TimeSpan"/> of the same length.
        /// A <see cref="System.TimeSpan"/> as an object is never equal.
        /// </summary>
        /// <param name="obj">The object to compare with.</param>
        /// <returns>Whether or not the duration and the object are equal.</returns>
        public override readonly bool Equals([NotNullWhen(true)] object? obj)
        {
            return obj is TimeSpan other && Equals(other);
        }

        /// <summary>
        /// Returns <see langword="true"/> if both durations have the same length.
        /// </summary>
        /// <param name="other">The other duration.</param>
        /// <returns>Whether or not the durations are equal.</returns>
        public readonly bool Equals(TimeSpan other)
        {
            return _totalMicroseconds == other._totalMicroseconds;
        }

        /// <summary>
        /// Serves as the hash function for <see cref="TimeSpan"/>.
        /// </summary>
        /// <returns>A hash code for this duration.</returns>
        public override readonly int GetHashCode()
        {
            return _totalMicroseconds.GetHashCode();
        }
    }
}
