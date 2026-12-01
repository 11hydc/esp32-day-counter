from datetime import datetime, timezone
import sys


def main():
    if len(sys.argv) != 2:
        print("用法: python date_to_epoch.py 2024-01-19")
        print("带时间也行: python date_to_epoch.py \"2024-01-19 20:00\"")
        sys.exit(1)

    text = sys.argv[1].strip()
    fmt = "%Y-%m-%d %H:%M" if ":" in text else "%Y-%m-%d"
    dt = datetime.strptime(text, fmt).replace(tzinfo=timezone.utc)
    print(int(dt.timestamp()))


if __name__ == "__main__":
    main()
