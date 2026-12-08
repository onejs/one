export type MailComposeResult = 'cancelled' | 'saved' | 'sent' | 'failed';
export type MessageComposeResult = 'cancelled' | 'sent' | 'failed';
export interface MessageAttachment {
    attachmentURL: string;
    attachmentAlternateFilename?: string;
}
