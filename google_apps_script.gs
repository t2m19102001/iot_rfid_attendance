// Dan doan code nay vao Google Apps Script (script.google.com) gan voi mot Google Sheet,
// sau do Deploy > New deployment > Web app, Execute as: Me, Who has access: Anyone.
// Lay URL sinh ra va dan vao bien scriptURL trong sketch.ino.

function doPost(e) {
  var sheet = SpreadsheetApp.getActiveSpreadsheet().getActiveSheet();
  var data = JSON.parse(e.postData.contents);

  sheet.appendRow([new Date(), data.uid, data.name]);

  return ContentService
    .createTextOutput(JSON.stringify({ result: "success" }))
    .setMimeType(ContentService.MimeType.JSON);
}
