// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

// Generated job data is prepended by prepare_adobe_tests.py. Only generated
// test documents are opened, rendered and saved; other documents stay open.
var oldDialogs = app.displayDialogs;
app.displayDialogs = DialogModes.NO;
var status = new File(filmvizStatusPath);
status.encoding = "UTF8";
status.open("w");
status.writeln("id\tstatus\tphotoshop\tprofile\tseconds\terror\tinput_profile");
try {
    for (var index = 0; index < filmvizJobs.length; ++index) {
        var job = filmvizJobs[index];
        var doc = null;
        var started = new Date().getTime();
        try {
            var input = new File(job.input);
            for (var existing = 0; existing < app.documents.length; ++existing) {
                try {
                    if (app.documents[existing].fullName.fsName == input.fsName)
                        throw new Error("Test input is already open; close it before rerunning.");
                } catch (checkError) {
                    if (checkError.message.indexOf("already open") >= 0) throw checkError;
                }
            }
            doc = app.open(input);
            var inputProfile = doc.colorProfileName;
            var look = new File(job.look);
            look.encoding = "UTF8";
            if (!look.open("r")) throw new Error("Cannot read the generated look definition");
            var lookXML = look.read();
            look.close();
            var descriptor = new ActionDescriptor();
            descriptor.putString(charIDToTypeID("CMod"), "Filter");
            descriptor.putEnumerated(charIDToTypeID("Sett"), charIDToTypeID("Sett"), charIDToTypeID("Cst "));
            descriptor.putString(charIDToTypeID("CamP"), "Embedded");
            descriptor.putString(charIDToTypeID("Look"), lookXML);
            descriptor.putDouble(charIDToTypeID("Ex12"), job.exposure);
            var zeros = ["Cr12", "Hi12", "Sh12", "Wh12", "Bk12", "Cl12", "ShpN", "LNR ", "CNR "];
            for (var z = 0; z < zeros.length; ++z)
                descriptor.putInteger(charIDToTypeID(zeros[z]), 0);
            executeAction(stringIDToTypeID("Adobe Camera Raw Filter"), descriptor, DialogModes.NO);
            doc.convertProfile("sRGB IEC61966-2.1", Intent.RELATIVECOLORIMETRIC, true, false);
            var options = new TiffSaveOptions();
            options.embedColorProfile = true;
            options.layers = false;
            doc.saveAs(new File(job.output), options, true, Extension.LOWERCASE);
            status.writeln(job.id + "\tOK\t" + app.version + "\t" + doc.colorProfileName + "\t" + ((new Date().getTime()-started)/1000) + "\t\t" + inputProfile);
            doc.close(SaveOptions.DONOTSAVECHANGES);
            doc = null;
        } catch (error) {
            status.writeln(job.id + "\tERROR\t" + app.version + "\t\t\t" + String(error).replace(/[\r\n\t]/g," ") + " line " + error.line);
        } finally {
            if (doc) doc.close(SaveOptions.DONOTSAVECHANGES);
            status.close();
            status.open("a");
        }
    }
} finally {
    status.close();
    app.displayDialogs = oldDialogs;
}
