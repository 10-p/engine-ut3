/*=============================================================================
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#include "UnrealEd.h"
#include "FileDialog.h"

#if defined(__WXUNIVERSAL__)
#include "FFileManagerUnix.h"
/** The toolkit's own file dialog reads a folder the system's way: the engine's folder (..\UTGame\...) is turned into it. */
static wxString SystemFolder( const wxString& Folder )
{
	return Folder.IsEmpty() ? Folder : wxString( *FFileManagerUnix::ConvertToUnixPath( Folder.AsChar16() ) );
}
#else
#define SystemFolder(Folder) (Folder)
#endif

WxFileDialog::WxFileDialog(wxWindow* parent, const wxString& message /* =  */, const wxString& defaultDir /* =  */, const wxString& defaultFile /* =  */, const wxString& wildcard /* =  */, long style /* = 0 */, const wxPoint& pos /* = wxDefaultPosition */) : 
wxFileDialog(parent, message, SystemFolder(defaultDir), defaultFile, wildcard, style, pos)
{

}

/**
 * Overloaded version of the normal wxFileDialog ShowModal function.  This function calls the parent's ShowModal, and then resets the FileManager directory
 * to the default directory before returning.
 * @return Returns wxID_OK if the user pressed OK, and wxID_CANCEL otherwise.
 */
int WxFileDialog::ShowModal()
{
	MakeModal(true);
	const int ReturnCode = wxFileDialog::ShowModal();
	MakeModal(false);

	GFileManager->SetDefaultDirectory();
	return ReturnCode;
}
