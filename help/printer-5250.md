<!-- dialog: IDD_PRINTER_5250 -->
# Session Parameters for a 5250 printer

- `Host code page`: the characters of the host.
- `Device names`: the names of the printer on the host. An empty field lets the host make a name.
- `Message queue and library`: where the host sends the messages about the printer.
- `Font number on the host`: the font that the host selects, for example 11 for Courier.

## Host Print Transform

- `The host makes the data for the model of your printer`: use this if the printer has no good driver. Then select its model.
- `Model`: you can type a name that is not in the list, for example *HP5.
- `Paper sources 1 and 2` and `Envelope`: the paper in the printer.
- `Code page 899`: the printer has this code page.
- `Customizing object, library`: an object on the host with your own printer codes.

## All print jobs

- `Ignore a form feed at the start of a job`: this prevents an empty first page.
- `Print wide jobs on landscape paper`.
- `End a job after a pause (seconds, 0 is never)`: use this if the last page prints late.
- `Join jobs with a shorter pause (seconds, 0 is never)`: small jobs print as one job.
